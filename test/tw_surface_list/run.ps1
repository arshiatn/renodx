# The list of shaders that make a surface against the shader map (check_list.py: the bars and controls). No card, no build,
# about half a minute. -List: the list itself (list607.tsv until src\games\twattila\surface_targets.hpp exists, which it
# takes by itself then).
# Exit 1: they do not agree; 2: a file is missing, nothing was looked at.
param([string]$List = '', [string]$Map = '', [string]$Tdd = '', [string]$Owners = '')
$ErrorActionPreference = 'Stop'
$scratch = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218'
$header = Join-Path (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path 'src\games\twattila\surface_targets.hpp'
if ($List -eq '') { $List = $(if (Test-Path -LiteralPath $header) { $header } else { Join-Path $scratch 'night_1221\l6_fold\list607.tsv' }) }
if ($Map -eq '') { $Map = Join-Path $scratch 'night_1221\shader_map\twattila' }
if ($Tdd -eq '') { $Tdd = Join-Path $scratch 'shader_census\census_twattila_tdd.jsonl' }
if ($Owners -eq '') { $Owners = Join-Path $scratch 'night_1221\l6\owners.tsv' }
$missing = @($List, $Map, $Tdd, $Owners | Where-Object { -not (Test-Path -LiteralPath $_) })
if ($missing) { "nothing was looked at, missing: $missing"; exit 2 }
python -I (Join-Path $PSScriptRoot 'check_list.py') --list $List --map $Map --tdd $Tdd --owners $Owners
exit $LASTEXITCODE
