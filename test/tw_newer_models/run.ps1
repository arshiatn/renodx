# The question for NVIDIA's newer models (tests.cpp): no card, no internet, a few seconds. -Out: the build and run folder. -Faults: each planted fault
# in a mirror of the sources (the worktree is never written) must turn its own rows red (the last word of its line) and no other.
param([Parameter(Mandatory = $true)][string]$Out, [switch]$Faults)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$backend = 'src\games\talesofarise_dlss\ngx_backend.hpp'
$helper = 'src\games\twattila\dlaa_helper\main.cpp'
$reconstruction = 'src\games\twattila\dlaa_helper\rr_d3d12.hpp'
$generation = 'src\games\twattila\dlaa_helper\fg_d3d12.hpp'
$plants = [ordered]@{
  none      = $null
  model     = @($backend, 'ask("Ray Reconstruction", NVSDK_NGX_Feature_RayReconstruction)', 'ask("Ray Reconstruction", NVSDK_NGX_Feature_SuperSampling)', '1c')
  program   = @($backend, '.EngineType = NVSDK_NGX_ENGINE_TYPE_CUSTOM, .EngineVersion', '.EngineType = NVSDK_NGX_ENGINE_TYPE_UNREAL, .EngineVersion', '1d')
  switch    = @($backend, 'if (GetEnvironmentVariableW(L"RENODX_TW_TEST_NO_NEWER_MODELS", nullptr, 0) != 0) {', 'if (false) {', '2')
  library   = @($backend, 'if (ray_reconstruction) {', 'if (true) {', '1a 1b')
  store     = @($backend, "from_store = from_store`r`n                   || (", 'from_store = from_store && (', '3c 3e')
  override  = @($backend, 'L"_override"', 'L"_other"', '3e')
  harness   = @($helper, 'if (warm_whole || replayable) return;', 'if (replayable) return;', '4c')
  recorder  = @($helper, "#if !defined(RENODX_RECORDER)`r`n    if (warm_whole || replayable) return;", "#if 1`r`n    if (warm_whole || replayable) return;", '4b')
  behind    = @($helper, '((backend.Settled() && !backend.Failed()) ? ', '(true ? ', '4d')
  started   = @($helper, '(reconstruction->Started() ? ', '(true ? ', '4e')
  runtime   = @($reconstruction, 'return initialized_ && !failed_; }', 'return !failed_; }', '4e')
  once      = @($helper, "    models_asked |= wanted;`r`n", '', '4f')
  beside    = @($helper, '    const std::string line = talesofarise::dlss::AskForNewerModels(', "    std::thread([] {}).detach();`r`n    const std::string line = talesofarise::dlss::AskForNewerModels(", '4g')
  uncalled  = @($helper, "    ask_for_models();`r`n    std::atomic_ref(shared->ready).store(", '    std::atomic_ref(shared->ready).store(', '4h')
  request   = @($helper, "    while (true) {`r`n      const DWORD woken = WaitForMultipleObjects(", "    while (true) {`r`n      ask_for_models();`r`n      const DWORD woken = WaitForMultipleObjects(", '4h')
  downloads = @($generation, 'if (GetEnvironmentVariableW(L"RENODX_TW_TEST_NO_NEWER_MODELS", nullptr, 0) == 0) {', 'if (true) {', '4i')
  held      = @($helper, 'if (wanted == 0 || !hold_requests()) return;', 'if (wanted == 0) return;', '4j')
  twice     = @($helper, '  const HANDLE waits[] = {request, game, scene_lost};', "  NVSDK_NGX_UpdateFeature(nullptr, NVSDK_NGX_Feature_SuperSampling);`r`n  const HANDLE waits[] = {request, game, scene_lost};", '4a')
  unheld    = @($helper, 'const bool answered_before = ready.exchange(twattila::dlaa_bridge::READY_WARMING) == ', 'const bool answered_before = ready.load() == ', '4k')
  early     = @($helper, "    const auto asked_at = std::chrono::steady_clock::now();`r`n", "    std::atomic_ref(shared->ready).store(twattila::dlaa_bridge::READY_WARMED);`r`n    const auto asked_at = std::chrono::steady_clock::now();`r`n", '4k')
}
$wrong = @()
foreach ($name in $plants.Keys) {
  if ($name -ne 'none' -and -not $Faults) { continue }
  $root = $repoRoot
  $build = Join-Path $Out $name
  New-Item -ItemType Directory -Force -Path $build | Out-Null
  $rows = ''
  if ($name -ne 'none') {
    $file, $old, $new, $rows = $plants[$name]
    $root = Join-Path $build 's'
    foreach ($folder in 'games\twattila', 'games\talesofarise_dlss', 'utils', 'mods') {
      & robocopy (Join-Path $repoRoot "src\$folder") (Join-Path $root "src\$folder") *.h *.hpp *.cpp /S /PURGE /NFL /NDL /NJH /NJS /NP | Out-Null
      if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
    }
    $text = [IO.File]::ReadAllText((Join-Path $repoRoot $file))
    if (([regex]::Matches($text, [regex]::Escape($old))).Count -ne 1) { throw "${name}: its text is not there exactly once" }
    [IO.File]::WriteAllText((Join-Path $root $file), $text.Replace($old, $new))
  }
  Set-Location -LiteralPath $build
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $root /I $repoRoot /I "$repoRoot\external\reshade" /I "$repoRoot\external\DLSS\include" /I "$repoRoot\external\frozen\include" /I "$repoRoot\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:newer_models.exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib version.lib "$repoRoot\external\DLSS\lib\Windows_x86_64\x64\nvsdk_ngx_s.lib" d3d12.lib dxgi.lib advapi32.lib shell32.lib
  if ($LASTEXITCODE -ne 0) { throw "newer models test compile failed: $name" }
  $lines = & (Join-Path $build 'newer_models.exe') $root
  $red = $LASTEXITCODE -ne 0
  $failed = @($lines | Where-Object { $_ -like 'FAIL*' })
  $right = $red -eq ($name -ne 'none') -and (@($failed | ForEach-Object { ($_ -split ' ')[1] }) -join ' ') -eq $rows
  if ($name -eq 'none') { $lines } else { "fault ${name}: $(if ($right) { 'red, as it must' } else { "NOT as it must (rows $rows)" }): $($failed -join '; ')" }
  if (-not $right) { $wrong += $name }
}
if ($wrong) { throw "newer models test failed: $($wrong -join ', ')" }
'newer models test passed'
exit 0  # not the last fault's 1, which the build cache's wrapper would hand on
