# Feature 006: train the yawn (mouth) model on this PC (CPU) and copy mouth_yawn.espdl into the firmware.
# Uses the Python environment of the eye training (build\eye-train\venv) and adds MediaPipe to it.
# Data: put the YawDD videos under build\yawn-train\yawdd\ first (see train_yawn.py).
# After each attempt the window waits: build\yawn-train\go.flag = train again, done.flag = exit. ASCII only.
$ErrorActionPreference = 'Continue'
$here  = Split-Path -Parent $MyInvocation.MyCommand.Path
$repo  = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $here))
$root  = Join-Path $repo 'build\yawn-train'
New-Item -ItemType Directory -Force -Path (Join-Path $root 'yawdd') | Out-Null
$status = Join-Path $root 'status.txt'
Remove-Item $status -ErrorAction SilentlyContinue
foreach ($f in 'go.flag', 'done.flag') { Remove-Item (Join-Path $root $f) -ErrorAction SilentlyContinue }
function Say($m) { $l = ('{0:HH:mm:ss} {1}' -f (Get-Date), $m); Add-Content -Path $status -Value $l; Write-Host $l }

$eye  = Join-Path $repo 'build\eye-train'
$vpy  = Join-Path $eye 'venv\Scripts\python.exe'
$uv   = Join-Path $eye 'boot\Scripts\uv.exe'
if (-not (Test-Path $vpy)) {
  Say 'SETUP: no build\eye-train\venv yet, running the eye training setup first'
  Say 'FAILED: run spikes\003-face-eye\training\train_eye.bat once (it installs Python, PyTorch and esp-ppq)'
  exit 1
}
$slog = Join-Path $root 'setup.log'
& $vpy -c "import mediapipe" 2>$null
if ($LASTEXITCODE -ne 0) {
  Say 'SETUP: installing MediaPipe'
  & $uv pip install --python $vpy "mediapipe<0.11" 2>&1 | Tee-Object -FilePath $slog -Append
  & $vpy -c "import mediapipe; print('mediapipe', mediapipe.__version__)" 2>&1 | Tee-Object -FilePath $slog -Append
  if ($LASTEXITCODE -ne 0) { Say 'FAILED: MediaPipe (see setup.log)'; exit 1 }
}
Say 'SETUP: ok'
$models = Join-Path $repo 'components\face_eye\models'
$env:PYTHONUNBUFFERED = '1'
while ($true) {
  Say 'TRAIN: start (read videos, label frames, train, quantise; about 30-90 minutes on CPU)'
  # D-024: crops from this board's camera, when tools\crops_from_log.py has made some
  $board = Join-Path $repo 'build\board-crops'
  $extra = @()
  if (Get-ChildItem -Path $board -Filter *.npz -ErrorAction SilentlyContinue) { $extra = @('--board', $board); Say 'TRAIN: with board crops' }
  & $vpy (Join-Path $here 'train_yawn.py') --out $root --firmware-models $models @extra 2>&1 | Tee-Object -FilePath (Join-Path $root 'train.log')
  if ($LASTEXITCODE -ne 0) { Say 'FAILED: training (see train.log)' } else { Say 'TRAIN: done, model copied to components\face_eye\models' }
  Say 'WAIT: go.flag = train again, done.flag = exit'
  $cmd = $null
  for ($i = 0; $i -lt 3600 -and -not $cmd; $i++) {
    if (Test-Path (Join-Path $root 'done.flag')) { $cmd = 'done' }
    elseif (Test-Path (Join-Path $root 'go.flag')) { $cmd = 'go' }
    else { Start-Sleep -Seconds 2 }
  }
  Remove-Item (Join-Path $root 'go.flag') -ErrorAction SilentlyContinue
  if (-not $cmd -or $cmd -eq 'done') { Say 'EXIT'; break }
}
