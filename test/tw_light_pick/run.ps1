# Torch and Fire Shadows' pick and its march's cull on the graphics card (tests.cpp: the cases): Attila's shaders compiled
# from this tree and from $Base (the commit before the fixes) with the build's fxc flags, and the test exe, in
# tools\tw\testbin\tw_light_pick\<worktree> (the maintainer's excluded folder) or -OutDir. The run under a shared ticket of tools\tw's
# GPU lock (-NoLock: the caller holds it); it takes a few seconds and less than 1 GB.
# RENODX_TW_TEST_STEP=build: built, not run (through tools\tw\lab\build_lock.py). -NoBuild: run what is built.
param([string]$Base = '68a04d634', [string]$OutDir = '', [switch]$NoLock, [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = if ($OutDir) { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_light_pick') (Split-Path -Leaf $repairRoot) }
if (-not $NoBuild) {
  $fxc = Join-Path $repairRoot 'bin\fxc.exe'
  $forms = @('sss_lights_reach', 'sss_lights', 'sss_bend_lights', 'sss_bend_lights_short_precise')
  $files = @('sss.hlsli', 'sss_dispatch.hlsli', 'bend_sss_gpu.hlsli', 'sss_bend.cs_5_0.hlsl', 'sss_bend_extended.cs_5_0.hlsl',
             'sss_bend_lights_short.cs_5_0.hlsl') +
           @($forms | ForEach-Object { "$_.cs_5_0.hlsl" })
  $baseSource = Join-Path $testBuild 'base_src'
  New-Item -ItemType Directory -Force -Path $baseSource | Out-Null
  foreach ($name in $files) {
    $text = (& git -C $repairRoot show "${Base}:src/games/twattila/$name") -join "`n"
    if ($LASTEXITCODE -ne 0) { throw "git show ${Base}:src/games/twattila/$name failed" }
    [IO.File]::WriteAllText((Join-Path $baseSource $name), $text + "`n")
  }
  $compile = {
    param([string]$Source, [string]$Out, [string[]]$Defines = @())
    $ErrorActionPreference = 'Continue'
    $output = & $fxc $Source -T cs_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG @Defines /Gec /nologo /O3 /Qstrip_reflect -E main -Fo $Out 2>&1
    if ($LASTEXITCODE -ne 0) { throw "fxc $Source failed: $($output -join ' ')" }
  }
  foreach ($form in $forms) {
    & $compile (Join-Path $repairRoot "src\games\twattila\$form.cs_5_0.hlsl") (Join-Path $testBuild "tree_$form.cso")
    & $compile (Join-Path $baseSource "$form.cs_5_0.hlsl") (Join-Path $testBuild "base_$form.cso")
  }
  & $compile (Join-Path $repairRoot 'src\games\twattila\sss_lights_whole.cs_5_0.hlsl') (Join-Path $testBuild 'tree_sss_lights_whole.cso')
  # Thread 0 writes the lights (u3), the others read them: a barrier with device memory between the two, in the compiled code.
  $synced = {
    param([string]$Shader)
    $code = @(& $fxc /nologo /dumpbin (Join-Path $testBuild "$Shader.cso"))
    if ($LASTEXITCODE -ne 0) { throw "fxc /dumpbin $Shader failed" }
    $read = @($code | Select-String -Pattern '^\s*ld_structured.*\bu3\.')
    $write = @($code | Select-String -Pattern '^\s*store_structured\S* u3\.' | Where-Object { $read.Count -ne 0 -and $_.LineNumber -lt $read[0].LineNumber })
    if ($write.Count -eq 0) { throw "$Shader`: the lights' writes or reads are not in its code" }
    @($code | Select-String -Pattern '^\s*sync_uglobal\S*_t\b' | Where-Object { $_.LineNumber -gt $write[-1].LineNumber -and $_.LineNumber -lt $read[0].LineNumber }).Count -ne 0
  }
  foreach ($form in @('sss_lights_reach', 'sss_lights', 'sss_lights_whole')) {
    if (-not (& $synced "tree_$form")) { throw "FAIL $form`: no barrier with device memory between the lights' writes and their reads" }
  }
  if (& $synced 'base_sss_lights') { throw 'FAIL the control: the base has the barrier too' }
  'The lights'' writes and reads: a barrier with device memory between them in all three forms, none in the base.'
  # Case 3: the pick with Bend's own dispatch list, the base's.
  foreach ($form in @('sss_lights_reach', 'sss_lights_whole')) {
    & $compile (Join-Path $repairRoot "src\games\twattila\$form.cs_5_0.hlsl") (Join-Path $testBuild "list1_$form.cso") @('/D', 'BEND_SSS_TEST_LIST=1')
  }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Push-Location -LiteralPath $testBuild
  try {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$PSScriptRoot\tests.cpp" /Fe:light_pick.exe /link d3d11.lib dxgi.lib
    if ($LASTEXITCODE -ne 0) { throw 'tests.cpp compile failed' }
  } finally {
    Pop-Location
  }
}
$ErrorActionPreference = 'Continue'  # the exe's stderr lines are its own report, its exit code the verdict
Invoke-OnCard (Join-Path $testBuild 'light_pick.exe') @($testBuild) -Minutes 2 -VramGb 1 -RamGb 1 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw "tw_light_pick failed (exit $LASTEXITCODE)" }
