# Tales of Arise's own tests (src/games/talesofarise/tests): test/tw_expeditions_unit's runner for this game (build the
# talesofarise target first). -OutDir, -Tests, -Lock, -Warp, -NoLock: as there.
param([string]$OutDir = '', [string]$Tests = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
& (Join-Path $PSScriptRoot '..\tw_expeditions_unit\run.ps1') -OutDir $OutDir -Tests $Tests -Game talesofarise -Lock $Lock `
    -Warp:$Warp -NoLock:$NoLock
if ($LASTEXITCODE -eq 2) { exit 2 }  # nothing ran: -Tests names none
