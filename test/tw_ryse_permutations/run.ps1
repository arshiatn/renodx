# Ryse's pixel shader permutations against the game's bytes on the graphics card (tests.cpp). Needs the add-on built (the
# repository's build\rysesonofrome.include\embed\*.cso) and -GameShaders: the folders with the game's 0x<hash>.ps_5_0.cso
# (ShaderCache.pak's and the frame dumps'; only read). -OutDir: where the test's exe goes (default
# build\tw_ryse_permutations_test). The run holds a shared ticket of tools/tw's GPU lock (tw_run_on_card.ps1); -NoLock: the
# caller already holds it.
param([string[]]$GameShaders = @(), [int]$Width = 3840, [int]$Height = 2160, [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $PSScriptRoot '..\built_shaders.ps1')
Assert-BuiltShaders $root "$root\build\rysesonofrome.include"
if ($GameShaders.Count -eq 0) {
  $GameShaders = @((Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nontw\ryse\rym_shaders\hlsl'),
                   (Join-Path $root 'bin\cmd_Decompiler-1.3.16\dump_shader_ryse'), (Join-Path $root 'bin\cmd_Decompiler-1.3.16\dump_shader_ryse2'))
}
$build = if ($OutDir -ne '') { $OutDir } else { Join-Path $root 'build\tw_ryse_permutations_test' }
New-Item -ItemType Directory -Force -Path $build | Out-Null
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $build
& 'C:\Program Files\LLVM\bin\clang-cl.exe' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $root "$PSScriptRoot\tests.cpp" /Fe:ryse_permutations.exe /link d3d11.lib d3dcompiler.lib dxgi.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'Ryse permutation test compile failed' }
Invoke-OnCard -Exe (Join-Path $build 'ryse_permutations.exe') -Arguments (@($root, "$Width", "$Height") + $GameShaders) -Minutes 3 -VramGb 2 -RamGb 2 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'Ryse permutation test failed' }
