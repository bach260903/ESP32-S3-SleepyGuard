# Train the eye open/closed model on this PC (CPU) and copy eye_state.espdl into the firmware.
# Everything is installed under <repo>\build\eye-train, ESP-IDF is not touched.
# After each attempt the window waits: build\eye-train\go.flag = train again, done.flag = exit.
# ASCII only.
$ErrorActionPreference = 'Continue'
$here   = Split-Path -Parent $MyInvocation.MyCommand.Path
$spike  = Split-Path -Parent $here
$repo   = Split-Path -Parent (Split-Path -Parent $spike)
$root   = Join-Path $repo 'build\eye-train'
New-Item -ItemType Directory -Force -Path $root | Out-Null
$status = Join-Path $root 'status.txt'
Remove-Item $status -ErrorAction SilentlyContinue
foreach ($f in 'go.flag', 'done.flag') { Remove-Item (Join-Path $root $f) -ErrorAction SilentlyContinue }
function Say($m) { $l = ('{0:HH:mm:ss} {1}' -f (Get-Date), $m); Add-Content -Path $status -Value $l; Write-Host $l }

$idfpy = 'C:\Users\Asus\.espressif\python_env\idf5.5_py3.14_env\Scripts\python.exe'
if (-not (Test-Path $idfpy)) { Say "FAILED: missing $idfpy"; exit 1 }
$boot = Join-Path $root 'boot'
$venv = Join-Path $root 'venv'
$vpy  = Join-Path $venv 'Scripts\python.exe'
$uv   = Join-Path $boot 'Scripts\uv.exe'
$slog = Join-Path $root 'setup.log'

if (-not (Test-Path $vpy)) {
  Say 'SETUP: bootstrap venv with uv'
  & $idfpy -m venv $boot 2>&1 | Tee-Object -FilePath $slog -Append
  & (Join-Path $boot 'Scripts\python.exe') -m pip install --upgrade uv 2>&1 | Tee-Object -FilePath $slog -Append
  if (-not (Test-Path $uv)) { Say 'FAILED: uv not installed (see setup.log)'; exit 1 }
  Say 'SETUP: Python 3.11 venv'
  & $uv venv --python 3.11 $venv 2>&1 | Tee-Object -FilePath $slog -Append
  if (-not (Test-Path $vpy)) { Say 'FAILED: venv (see setup.log)'; exit 1 }
  Say 'SETUP: PyTorch CPU'
  & $uv pip install --python $vpy torch torchvision --index-url https://download.pytorch.org/whl/cpu 2>&1 | Tee-Object -FilePath $slog -Append
  Say 'SETUP: other packages'
  & $uv pip install --python $vpy numpy opencv-python-headless pillow pyarrow huggingface_hub onnx onnxruntime onnxsim 2>&1 | Tee-Object -FilePath $slog -Append
  & $uv pip install --python $vpy esp-ppq 2>&1 | Tee-Object -FilePath $slog -Append
  & $vpy -c "import torch, esp_ppq, cv2, onnxruntime; print('torch', torch.__version__)" 2>&1 | Tee-Object -FilePath $slog -Append
  if ($LASTEXITCODE -ne 0) {
    Say 'SETUP: esp-ppq from PyPI failed, trying GitHub'
    & $uv pip install --python $vpy "git+https://github.com/espressif/esp-ppq" 2>&1 | Tee-Object -FilePath $slog -Append
    & $vpy -c "import torch, esp_ppq, cv2, onnxruntime" 2>&1 | Tee-Object -FilePath $slog -Append
    if ($LASTEXITCODE -ne 0) { Remove-Item -Recurse -Force $venv -ErrorAction SilentlyContinue; Say 'FAILED: packages (see setup.log)'; exit 1 }
  }
  Say 'SETUP: ok'
} else { Say 'SETUP: venv already there' }
# Windows certificate store for Python HTTPS (antivirus HTTPS scanning, proxies)
& $uv pip install --python $vpy truststore 2>&1 | Tee-Object -FilePath $slog -Append | Out-Null

$models = Join-Path $spike 'firmware\main\models'
$env:PYTHONUNBUFFERED = '1'
while ($true) {
  Say 'TRAIN: start (download data, train, quantise; about 20-40 minutes on CPU)'
  & $vpy (Join-Path $here 'train_eye.py') --out $root --firmware-models $models 2>&1 | Tee-Object -FilePath (Join-Path $root 'train.log')
  if ($LASTEXITCODE -ne 0) { Say 'FAILED: training (see train.log)' } else { Say 'TRAIN: done, model copied to firmware\main\models' }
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
