# The helper's pipelines are made ahead on compiler threads (R-2595): pipeline_list.py reads rt_d3d12.hpp (no build, no card, < 1 s)
# and must find each of its planted faults. Run it at every merge that touches RtScene12::Initialize.
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
& python -I (Join-Path $PSScriptRoot 'pipeline_list.py') (Join-Path $repairRoot 'src\games\twattila\dlaa_helper\rt_d3d12.hpp')
if ($LASTEXITCODE -ne 0) { throw "Pipeline list test failed (exit ${LASTEXITCODE})" }
