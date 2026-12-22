# Tales of Arise's own tests (src/games/talesofarise/tests): test/tw_expeditions_unit's runner for this game (build the
# talesofarise target first). -OutDir, -Tests, -Lock, -NoLock: as there.
param([string]$OutDir = '', [string]$Tests = '', [string]$Lock = '', [switch]$NoLock)
& (Join-Path $PSScriptRoot '..\tw_expeditions_unit\run.ps1') -OutDir $OutDir -Tests $Tests -Game talesofarise -Lock $Lock `
    -NoLock:$NoLock
