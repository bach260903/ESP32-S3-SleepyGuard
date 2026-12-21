# D-024: train the eye CNN (v2 size, same speed on the board) on the public crops plus this board's own
# crops (build\board-crops, made by tools\crops_from_log.py). Reuses build\eye-train (Python, cached MRL and
# HF crops). Output in build\eye-train-board: compare report.json with build\eye-train\report_v2.json, then
# try the model on the board before replacing components\face_eye\models\eye_state_v2.espdl. ASCII only.
$ErrorActionPreference = 'Continue'
$here  = Split-Path -Parent $MyInvocation.MyCommand.Path
$repo  = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $here))
$root  = Join-Path $repo 'build\eye-train-board'
New-Item -ItemType Directory -Force -Path $root | Out-Null
$status = Join-Path $root 'status.txt'
function Say($m) { $l = ('{0:HH:mm:ss} {1}' -f (Get-Date), $m); Add-Content -Path $status -Value $l; Write-Host $l }
$eye   = Join-Path $repo 'build\eye-train'
$vpy   = Join-Path $eye 'venv\Scripts\python.exe'
$board = Join-Path $repo 'build\board-crops'
if (-not (Test-Path $vpy)) { Say 'FAILED: run spikes\003-face-eye\training\train_eye.bat once first'; exit 1 }
if (-not (Get-ChildItem -Path $board -Filter *.npz -ErrorAction SilentlyContinue)) {
  Say 'FAILED: no board crops: run the capture build, then python tools\crops_from_log.py <log>'; exit 1
}
$env:PYTHONUNBUFFERED = '1'
Say 'TRAIN: start (public + board crops, v2 size; about 20-40 minutes on CPU)'
& $vpy (Join-Path $repo 'spikes\003-face-eye\training\train_eye.py') --arch v2 --out $root --data-dir (Join-Path $eye 'data') --board $board 2>&1 | Tee-Object -FilePath (Join-Path $root 'train.log')
if ($LASTEXITCODE -ne 0) { Say 'FAILED: training (see train.log)' } else { Say 'TRAIN: done, see build\eye-train-board\report.json' }
