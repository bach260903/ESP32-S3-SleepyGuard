# Feature 006: make the mouth crops and train the yawn model on this PC (CPU). Everything stays under
# build\yawn-train. Two Python environments: venv-mp only measures lips (MediaPipe 0.10.21 needs an older
# numpy), build\eye-train\venv trains and quantises. YawDD videos under build\yawn-train\yawdd\ are optional.
# The model is not copied into the firmware: check build\yawn-train\report.json first.
# After each attempt the window waits: build\yawn-train\go.flag = run again, done.flag = exit. ASCII only.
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
$mpv  = Join-Path $root 'venv-mp'
$mpy  = Join-Path $mpv 'Scripts\python.exe'
$slog = Join-Path $root 'setup.log'
if (-not (Test-Path $vpy) -or -not (Test-Path $uv)) {
  Say 'FAILED: run spikes\003-face-eye\training\train_eye.bat once (it installs Python, PyTorch and esp-ppq)'
  exit 1
}
if (-not (Test-Path $mpy)) {
  Say 'SETUP: Python environment for MediaPipe'
  & $uv venv --python 3.11 $mpv 2>&1 | Tee-Object -FilePath $slog -Append
}
& $mpy -c "import mediapipe as mp, huggingface_hub, pyarrow, truststore; mp.solutions.face_mesh" 2>$null
if ($LASTEXITCODE -ne 0) {
  Say 'SETUP: installing MediaPipe 0.10.21'
  & $uv pip install --python $mpy "mediapipe==0.10.21" "numpy<2" "pyarrow==25.0.1" huggingface_hub truststore 2>&1 | Tee-Object -FilePath $slog -Append
  & $mpy -c "import mediapipe as mp, huggingface_hub, pyarrow, truststore; mp.solutions.face_mesh; print('mediapipe', mp.__version__)" 2>&1 | Tee-Object -FilePath $slog -Append
  if ($LASTEXITCODE -ne 0) { Say 'FAILED: MediaPipe (see setup.log)'; exit 1 }
}
Say 'SETUP: ok'
$env:PYTHONUNBUFFERED = '1'
$env:PYTHONIOENCODING = 'utf-8'
while ($true) {
  Say 'DATA: start (download about 1.3 GB of pictures the first time, measure the lips)'
  & $mpy (Join-Path $here 'mouth_data.py') --out $root --coe (Join-Path $eye 'data\hf') 2>&1 | Tee-Object -FilePath (Join-Path $root 'data.log')
  if ($LASTEXITCODE -ne 0) { Say 'DATA: FAILED for at least one source (see data.log), training with the rest' } else { Say 'DATA: ok' }
  # D-024: crops from this board's camera, when tools\crops_from_log.py has made some
  $board = Join-Path $repo 'build\board-crops'
  $extra = @()
  if (Get-ChildItem -Path $board -Filter *.npz -ErrorAction SilentlyContinue) { $extra = @('--board', $board); Say 'TRAIN: with board crops' }
  Say 'TRAIN: start'
  & $vpy (Join-Path $here 'train_yawn.py') --out $root @extra 2>&1 | Tee-Object -FilePath (Join-Path $root 'train.log')
  if ($LASTEXITCODE -ne 0) { Say 'TRAIN: FAILED (see train.log)' } else { Say 'TRAIN: done, see report.json' }
  Say 'WAIT: go.flag = run again, done.flag = exit'
  $cmd = $null
  for ($i = 0; $i -lt 3600 -and -not $cmd; $i++) {
    if (Test-Path (Join-Path $root 'done.flag')) { $cmd = 'done' }
    elseif (Test-Path (Join-Path $root 'go.flag')) { $cmd = 'go' }
    else { Start-Sleep -Seconds 2 }
  }
  Remove-Item (Join-Path $root 'go.flag') -ErrorAction SilentlyContinue
  if (-not $cmd -or $cmd -eq 'done') { Say 'EXIT'; break }
}
