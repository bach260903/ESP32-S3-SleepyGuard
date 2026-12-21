# Main-firmware runner for Claude-driven board checks: build + flash + capture each time
# build\board-run\go.flag appears. go.flag holds one line: "<seconds> <log path relative to repo> [scenario]",
# for example "125 reports/001-camera/30-d017-copy20-125s.log"; seconds 0 = build only. done.flag (or 1 h idle) exits.
# A next.flag written while the runner is closed becomes go.flag when it starts.
# Status lines go to build\board-run\status.txt. ASCII only.
$ErrorActionPreference = 'Continue'
$repo   = Split-Path -Parent $PSScriptRoot
$root   = Join-Path $repo 'build\board-run'
New-Item -ItemType Directory -Force -Path $root | Out-Null
$status = Join-Path $root 'status.txt'
Remove-Item $status -ErrorAction SilentlyContinue
foreach ($f in 'go.flag', 'done.flag') { Remove-Item (Join-Path $root $f) -ErrorAction SilentlyContinue }
# a job queued while the runner was closed (next.flag, same format as go.flag) starts right away
if (Test-Path (Join-Path $root 'next.flag')) { Move-Item (Join-Path $root 'next.flag') (Join-Path $root 'go.flag') -Force }
function Say($m) { $l = ('{0:HH:mm:ss} {1}' -f (Get-Date), $m); Add-Content -Path $status -Value $l; Write-Host $l }

$IDF   = 'C:\Projects\esp-idf-v5.5.2'
$TOOLS = 'C:\Users\Asus\.espressif'
$PYENV = Join-Path $TOOLS 'python_env\idf5.5_py3.14_env'
$py    = Join-Path $PYENV 'Scripts\python.exe'
$idfpy = Join-Path $IDF 'tools\idf.py'
foreach ($p in @($IDF, $py)) { if (-not (Test-Path $p)) { Say "FAILED: missing $p"; exit 1 } }
$env:IDF_PATH = $IDF; $env:IDF_TOOLS_PATH = $TOOLS; $env:IDF_PYTHON_ENV_PATH = $PYENV
$kv = & $py (Join-Path $IDF 'tools\idf_tools.py') export --format key-value 2>$null
foreach ($l in $kv) {
  if ($l -match '^([^=]+)=(.*)$') {
    $v = $Matches[2].Replace('%PATH%', $env:PATH).Replace('$PATH', $env:PATH)
    Set-Item -Path ('Env:' + $Matches[1]) -Value $v
  }
}
if (-not (Get-Command cmake -ErrorAction SilentlyContinue) -or -not (Get-Command ninja -ErrorAction SilentlyContinue)) { Say 'FAILED: cmake/ninja not on PATH'; exit 1 }
Say 'ENV: ok'
Set-Location $repo

while ($true) {
  Say 'WAIT: go.flag = build+flash+capture, done.flag = exit'
  $cmd = $null
  for ($i = 0; $i -lt 1800 -and -not $cmd; $i++) {
    if (Test-Path (Join-Path $root 'done.flag')) { $cmd = 'done' }
    elseif (Test-Path (Join-Path $root 'go.flag')) { $cmd = 'go' }
    else { Start-Sleep -Seconds 2 }
  }
  if (-not $cmd -or $cmd -eq 'done') { Say 'EXIT'; break }
  $job = (Get-Content (Join-Path $root 'go.flag') -Raw).Trim() -split '\s+'
  Remove-Item (Join-Path $root 'go.flag') -ErrorAction SilentlyContinue
  $secs = 125; $out = 'build\board-run\capture.log'; $scenario = $null
  if ($job.Count -ge 1 -and $job[0] -match '^\d+$') { $secs = [int]$job[0] }
  if ($job.Count -ge 2) { $out = $job[1] }
  if ($job.Count -ge 3) { $scenario = Join-Path $repo $job[2] }
  $outPath = Join-Path $repo $out
  $base = [System.IO.Path]::ChangeExtension($outPath, $null).TrimEnd('.')

  Say 'BUILD: start'
  & $py $idfpy build 2>&1 | Tee-Object -FilePath "$base-build.txt"
  if ($LASTEXITCODE -ne 0) { Say "FAILED: build (see $base-build.txt)"; continue }
  Copy-Item (Join-Path $repo 'sdkconfig') "$base-sdkconfig.txt" -Force
  Say 'BUILD: ok'
  if ($secs -eq 0) { Say 'BUILD-ONLY: done (seconds = 0, no flash)'; continue }

  $ports = [System.IO.Ports.SerialPort]::GetPortNames()
  Say ('PORTS: ' + ($ports -join ','))
  if ($ports -contains 'COM4') { $port = 'COM4' } elseif ($ports.Count -eq 1) { $port = $ports[0] } else { Say 'FAILED: need COM4 or exactly one serial port'; continue }

  Say "FLASH: start on $port"
  & $py $idfpy -p $port flash 2>&1 | Tee-Object -FilePath "$base-flash.txt"
  if ($LASTEXITCODE -ne 0) { Say 'FAILED: flash (close other serial monitors)'; continue }
  Say 'FLASH: ok'

  if ($scenario) {
    Say "SCENARIO: $($job[2]) for $secs s to $out (watch the LED and listen)"
    & $py (Join-Path $repo 'tools\serial_scenario.py') --port $port --scenario $scenario --seconds $secs --output $outPath
  } else {
    Say "CAPTURE: $secs s to $out"
    & $py (Join-Path $repo 'tools\capture_serial.py') --port $port --seconds $secs --output $outPath --usb-jtag
  }
  if ($LASTEXITCODE -eq 0) { Say 'CAPTURE: done' } else { Say 'FAILED: capture' }
}
