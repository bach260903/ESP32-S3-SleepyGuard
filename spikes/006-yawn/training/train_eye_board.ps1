# Feature 006, D-024: retrain the eye CNN (v2 size, same speed on the board) for glasses: public crops with
# drawn glasses plus this board's own crops (build\board-crops, made by tools\crops_from_log.py). Reuses
# build\eye-train (Python, cached public crops). Output in build\eye-train-board, see report.json there.
# The model is not copied into the firmware. After each run the window waits: build\eye-train-board\go.flag
# = run again (its text is added to the command line, may be empty), done.flag = exit. ASCII only.
$ErrorActionPreference = 'Continue'
$here  = Split-Path -Parent $MyInvocation.MyCommand.Path
$repo  = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $here))
$root  = Join-Path $repo 'build\eye-train-board'
New-Item -ItemType Directory -Force -Path $root | Out-Null
$status = Join-Path $root 'status.txt'
Remove-Item $status -ErrorAction SilentlyContinue
foreach ($f in 'go.flag', 'done.flag') { Remove-Item (Join-Path $root $f) -ErrorAction SilentlyContinue }
function Say($m) { $l = ('{0:HH:mm:ss} {1}' -f (Get-Date), $m); Add-Content -Path $status -Value $l; Write-Host $l }
$eye   = Join-Path $repo 'build\eye-train'
$vpy   = Join-Path $eye 'venv\Scripts\python.exe'
$board = Join-Path $repo 'build\board-crops'
if (-not (Test-Path $vpy)) { Say 'FAILED: run spikes\003-face-eye\training\train_eye.bat once first'; exit 1 }
if (-not (Get-ChildItem -Path $board -Filter *.npz -ErrorAction SilentlyContinue)) {
  Say 'FAILED: no board crops: run the capture build, then python tools\crops_from_log.py <log>'; exit 1
}
$env:PYTHONUNBUFFERED = '1'
$env:PYTHONIOENCODING = 'utf-8'
$extra = @()
while ($true) {
  Say ('TRAIN: start ' + ($extra -join ' '))
  & $vpy (Join-Path $here 'train_eye_board.py') --out $root --data-dir (Join-Path $eye 'data') --board $board @extra 2>&1 | Tee-Object -FilePath (Join-Path $root 'train.log')
  if ($LASTEXITCODE -ne 0) { Say 'TRAIN: FAILED (see train.log)' } else { Say 'TRAIN: done, see report.json' }
  Say 'WAIT: go.flag = run again, done.flag = exit'
  $cmd = $null
  for ($i = 0; $i -lt 3600 -and -not $cmd; $i++) {
    if (Test-Path (Join-Path $root 'done.flag')) { $cmd = 'done' }
    elseif (Test-Path (Join-Path $root 'go.flag')) { $cmd = 'go' }
    else { Start-Sleep -Seconds 2 }
  }
  $extra = @()
  if ($cmd -eq 'go') {
    Start-Sleep -Milliseconds 500
    $t = (Get-Content (Join-Path $root 'go.flag') -Raw)
    if ($t -and $t.Trim()) { $extra = $t.Trim() -split '\s+' }
  }
  Remove-Item (Join-Path $root 'go.flag') -ErrorAction SilentlyContinue
  if (-not $cmd -or $cmd -eq 'done') { Say 'EXIT'; break }
}
