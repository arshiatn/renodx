# The hit materials' textures (R-2386 S3; src/games/twattila: hit_textures.h, hit_texture_pages.hpp, dlaa_helper/rt_hit_textures.hpp)
# between two processes, over the real bridge's shared fence (tests.cpp has the bars). amd64, on the card; and the state table of
# its helper's part (table.cpp), which needs no card.
# -Step build: shaders and exes (the build queue's part: build_lock.py run -- ... -Step build); -Step table: the state table, no
# ticket, -Threads of them, and its planted faults ($TableFaults, each in its own group's first row); -Step run: the cells, under a
# shared ticket of tools/tw's GPU lock; -Validate: the helper under D3D12's debug layer (slower). -Cells: names, comma-separated
# (default: every cell and planted fault that may share the card, about 4 minutes: split them by -Cells). It stops at the first
# cell that fails: a fault that resets the card would do it again in the next one, and Windows shows a blue screen after more
# than five resets in a minute. `life` and its faults life:rows and life:value: -Kind exclusive.
# `cell@fault`: a fault planted in the text of the add-on's or the helper's header ($Faults), an exe of its own in a folder of its name,
# whose cell must fail (exit 1).
# build_cache: side by side
param([ValidateSet('build', 'table', 'run')][string]$Step = 'run', [Parameter(Mandatory)][string]$OutDir, [string]$Cells = '', [double]$NeedVramGb = 3, [double]$NeedRamGb = 2, [int]$LimitSeconds = 360, [int]$Threads = 4, [switch]$Validate, [ValidateSet('shared', 'exclusive')][string]$Kind = 'shared')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
. (Join-Path $PSScriptRoot '..\tw_changed_text.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$out = [IO.Path]::GetFullPath($OutDir)
New-Item -ItemType Directory -Force -Path "$out\embed" | Out-Null
$Faults = @(
  # Formula: Remix's 8 textures that follow one.
  @{ Name = 'eight'; Cell = 'related'; File = 'dlaa_helper\rt_hit_textures.hpp'; From = 'RELATED_PER_TEXTURE = 16;'; To = 'RELATED_PER_TEXTURE = 8;' },
  # Wiring: a blend of textures is said to follow its colour map, which it has not.
  @{ Name = 'colour_leads'; Cell = 'related'; File = 'rt_material_table.hpp'; From = '    if ((form & MATERIAL_KIND) == MATERIAL_KIND_BLEND) {'; To = '    if (false) {' }
  # Formula: Remix's chunk, which it shares with all of its memory.
  @{ Name = 'chunk320'; Cell = 'masks_memory'; File = 'dlaa_helper\rt_hit_textures.hpp'; From = 'CHUNK_BYTES = {64ull << 20,'; To = 'CHUNK_BYTES = {320ull << 20,' }
  # Wiring: the masks are paid out of half of what is free, as the materials.
  @{ Name = 'no_floor'; Cell = 'masks_short'; File = 'dlaa_helper\rt_hit_textures.hpp'; From = '32 * MIB, fixed_bytes_ + other_bytes_ + tops_room_});'; To = '32 * MIB});' }
  # Wiring: the floor forgets what the materials keep.
  @{ Name = 'no_least'; Cell = 'masks_beside'; File = 'dlaa_helper\rt_hit_textures.hpp'; From = 'tops + least + largest_top'; To = 'tops + largest_top' }
  # Wiring: a page that is missing is never asked for; the helper never hears of the next set; new pages in use before it has them open.
  @{ Name = 'kind_never'; Cell = 'kinds'; File = 'hit_texture_pages.hpp'; From = '    kinds_wanted_ |= 1u << kind;'; To = '' }
  @{ Name = 'not_told'; Cell = 'kinds'; File = 'hit_texture_pages.hpp'; From = 'input.next_serial = (next_pages_ ? next_pages_->serial : 0);'; To = 'input.next_serial = 0;' }
  @{ Name = 'swap_early'; Cell = 'kinds'; File = 'hit_texture_pages.hpp'; From = '      next_pages_ = std::move(next);'; To = '      pages_ = std::move(next);' }
  # Wiring: a chunk ahead of its need for masks too.
  @{ Name = 'ahead'; Cell = 'masks_memory'; File = 'dlaa_helper\rt_hit_textures.hpp'; From = 'if (!materials_ || !pool.ahead'; To = 'if (!pool.ahead' }
  # Wiring: the views written while a list of before may still read them.
  @{ Name = 'views_at_once'; Cell = 'opened'; File = 'dlaa_helper\rt_hit_textures.hpp'; From = '    if (!wait()) return not_yet();'; To = '' }
  # An A8 texture copied into an R8 page, which D3D11 leaves out; its colour channels, which are 0, in place of its alpha.
  @{ Name = 'alpha_copied'; Cell = 'alpha'; File = 'hit_texture_pages.hpp'; From = 'if (route_ == ROUTE_BYTES && format != DXGI_FORMAT_A8_UNORM) {'; To = 'if (route_ == ROUTE_BYTES) {' }
  @{ Name = 'alpha_colour'; Cell = 'alpha_b'; File = 'hit_texture_pages.hpp'; From = '(format == DXGI_FORMAT_A8_UNORM ? 2u : 0u)'; To = '0u' }
  # Formula: the key of the mip after the first one.
  @{ Name = 'mip_after'; Cell = 'keys'; File = 'hit_texture_pages.hpp'; From = 'CopyMip(texture, kind, 0, place, size, part, across * down == 1);'; To = 'CopyMip(texture, kind, 1, place, size, part, across * down == 1);' }
)
$TableFaults = @(
  # A list's rows in the order they were set: a texture may have two, both written into one place without a barrier between them.
  @{ Name = 'row_twice'; Cell = 'roles'; File = 'dlaa_helper\rt_hit_textures.hpp'; From = '  std::map<uint32_t, HitTextureEntry> rows_;'; To = '  struct : std::vector<std::pair<uint32_t, HitTextureEntry>> { void insert_or_assign(uint32_t id, const HitTextureEntry& row) { emplace_back(id, row); } } rows_;' }
  # The first of the two stays, the empty one.
  @{ Name = 'row_first'; Cell = 'roles'; File = 'dlaa_helper\rt_hit_textures.hpp'; From = 'rows_.insert_or_assign(id, (texture.now.resource'; To = 'rows_.try_emplace(id, (texture.now.resource' }
)
if ($Step -eq 'build') {
  $ErrorActionPreference = 'Continue'
  Remove-Item "$out\embed\shaders.h" -ErrorAction SilentlyContinue
  foreach ($name in 'hit_texture_decode', 'hit_texture_decode_array', 'hit_texture_hash', 'hit_texture_hash_unorm') {
    & "$root\bin\fxc.exe" /nologo /T cs_5_0 /E main /O3 /WX /Qstrip_reflect /Fh "$out\embed\$name.h" /Vn "__$name" "$root\src\games\twattila\$name.cs_5_0.hlsl" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $name" }
    Add-Content -Encoding ascii "$out\embed\shaders.h" "#include `"./$name.h`""
  }
  & "$root\bin\dxc.exe" -nologo -T cs_6_5 -E main -O3 -WX -Fh "$out\trace.h" -Vn TRACE_SHADER "$PSScriptRoot\trace.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'dxc failed: trace.hlsl' }
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W3 /clang:-fno-access-control /DNOMINMAX /DWIN32=1 /DRENODX_TW_TEST_HIT_TEXTURES -Wno-missing-field-initializers /I $root /I $out /I "$root\external\reshade" /I "$root\external\reshade\include" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" "$root\src\games\twattila\dlaa_helper\remix\rtx_texture_streaming.cpp" /Fe:hit_textures.exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'compile failed' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W3 /clang:-fno-access-control /DNOMINMAX /DWIN32=1 /DRENODX_TW_TEST_HIT_TEXTURES -Wno-missing-field-initializers /I $root "$PSScriptRoot\table.cpp" "$root\src\games\twattila\dlaa_helper\remix\rtx_texture_streaming.cpp" /Fe:table.exe /link /OPT:REF /OPT:ICF user32.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'compile failed: table.cpp' }
  $twattila = "$root\src\games\twattila"
  foreach ($fault in $Faults + $TableFaults) {
    $changed = "$out\$($fault.Name)\$(Split-Path -Leaf $fault.File)"
    New-Item -ItemType Directory -Force -Path "$out\$($fault.Name)" | Out-Null
    Write-ChangedText "$twattila\$($fault.File)" $changed $fault.From $fault.To
    $overlay = Get-OverlayWords "$twattila\$($fault.File)" $changed
    if ($fault -in $TableFaults) {
      & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W3 /clang:-fno-access-control /DNOMINMAX /DWIN32=1 /DRENODX_TW_TEST_HIT_TEXTURES -Wno-missing-field-initializers @overlay /I $root "$PSScriptRoot\table.cpp" "$twattila\dlaa_helper\remix\rtx_texture_streaming.cpp" "/Fe:$($fault.Name)\table.exe" /link /OPT:REF /OPT:ICF user32.lib dxguid.lib
      if ($LASTEXITCODE -ne 0) { throw "compile failed: $($fault.Name)" }
      continue
    }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W3 /clang:-fno-access-control /DNOMINMAX /DWIN32=1 /DRENODX_TW_TEST_HIT_TEXTURES -Wno-missing-field-initializers @overlay /I $root /I $out /I "$root\external\reshade" /I "$root\external\reshade\include" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" "$twattila\dlaa_helper\remix\rtx_texture_streaming.cpp" "/Fe:$($fault.Name)\hit_textures.exe" /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $($fault.Name)" }
  }
  exit 0
}
if ($Step -eq 'table') {
  & "$out\table.exe" $Threads
  $failed = [int]($LASTEXITCODE -ne 0)
  foreach ($fault in $TableFaults) {
    & "$out\$($fault.Name)\table.exe" $fault.Cell 0 | Select-Object -Last 1
    $code = $LASTEXITCODE
    "$($fault.Cell)@$($fault.Name) : exit $code, $(if ($code -eq 1) { 'caught' } else { 'NOT caught' })"
    if ($code -ne 1) { ++$failed }
  }
  exit $failed
}
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1')
$needs = $(if ($Kind -eq 'shared') { @{NeedVramGb = $NeedVramGb; NeedRamGb = $NeedRamGb} } else { @{} })  # a shared ticket's only
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_hit_textures' -Kind $Kind -SettleS 0 @needs
$failed = 0
if ($Validate) { $env:RENODX_TW_TEST_VALIDATE = '1' }
try {
  Set-Location -LiteralPath $out
  foreach ($cell in $(if ($Cells) { $Cells -split ',' } else { & "$out\hit_textures.exe" list; $Faults | ForEach-Object { "$($_.Cell)@$($_.Name)" } })) {
    $asked, $planted = $cell -split '@'
    $folder = if ($planted) { "$out\$planted" } else { $out }
    Copy-Item -Force "$folder\hit_textures.exe" "$folder\renodx-tw-dlaa64.exe"  # the bridge starts its helper by this name beside itself
    $process = Start-Process -FilePath "$folder\hit_textures.exe" -ArgumentList $asked -PassThru -NoNewWindow -RedirectStandardOutput "$out\$($cell -replace ':', '_').txt" -RedirectStandardError "$out\$($cell -replace ':', '_').err.txt"
    $null = $process.Handle
    if (-not $process.WaitForExit($LimitSeconds * 1000)) { Stop-CardProgram $process; "$cell : STOPPED at $LimitSeconds s"; ++$failed; break }
    Get-Content "$out\$($cell -replace ':', '_').txt"
    for ($try = 0; $try -lt 30; ++$try) {  # the helper's: its own as long as it runs, which ends with the game
      try { Move-Item -Force "$out\helper.txt" "$out\$($cell -replace ':', '_').helper.txt" -ErrorAction Stop; break } catch { Start-Sleep -Milliseconds 100 }
    }
    Get-Content "$out\$($cell -replace ':', '_').helper.txt" -TotalCount 20 -ErrorAction SilentlyContinue
    if ($planted) { "$cell : exit $($process.ExitCode), $(if ($process.ExitCode -eq 1) { 'caught' } else { 'NOT caught' })" }
    if ($process.ExitCode -ne $(if ($planted) { 1 } else { 0 })) { ++$failed; Get-Content "$out\$($cell -replace ':', '_').err.txt"; break }
  }
} finally {
  Exit-GpuLock -Record $record
}
$(if ($failed -ne 0) { "STOPPED: $cell failed, the cells after it did not run" } else { 'every cell passed' })
exit $failed
