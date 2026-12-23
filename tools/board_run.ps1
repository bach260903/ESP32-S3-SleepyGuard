# Main-firmware runner for Claude-driven board checks: build + flash + capture each time
# build\board-run\go.flag appears. go.flag holds one line for each job: "<seconds> <log path relative to repo>
# [scenario|-] [config]", for example "125 reports/001-camera/30-d017-copy20-125s.log"; seconds 0 = build only.
# config = glasses builds build\board-run\sdkconfig.glasses in its own folder build\fw-glasses, so the normal build and
# the sdkconfig of the repo stay as they are. A scenario that ends in .py is run itself with --port, --seconds, --output.
# config = "=" leaves the board as it is, no build and no flash: "600 build/board-run/trips.log tools/read_trips.py =".
# done.flag (or 1 h idle) exits, -Once exits after the queued jobs.
# A next.flag written while the runner is closed becomes go.flag when it starts.
# Status lines go to build\board-run\status.txt. ASCII only.
param([switch]$Once)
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

$queue = New-Object System.Collections.Queue
$ran = $false
while ($true) {
  if ($queue.Count -eq 0) {
    if ($Once -and $ran) { Say 'EXIT (once)'; break }
    Say 'WAIT: go.flag = build+flash+capture, done.flag = exit'
    $cmd = $null
    for ($i = 0; $i -lt 1800 -and -not $cmd; $i++) {
      if (Test-Path (Join-Path $root 'done.flag')) { $cmd = 'done' }
      elseif (Test-Path (Join-Path $root 'go.flag')) { $cmd = 'go' }
      else { Start-Sleep -Seconds 2 }
    }
    if (-not $cmd -or $cmd -eq 'done') { Say 'EXIT'; break }
    $lines = @(Get-Content (Join-Path $root 'go.flag') | Where-Object { $_.Trim() })
    Remove-Item (Join-Path $root 'go.flag') -ErrorAction SilentlyContinue
    if ($lines.Count -eq 0) { $lines = @('125') }
    foreach ($l in $lines) { $queue.Enqueue($l.Trim()) }
  }
  $ran = $true
  $job = $queue.Dequeue() -split '\s+'
  $secs = 125; $out = 'build\board-run\capture.log'; $scenario = $null
  if ($job.Count -ge 1 -and $job[0] -match '^\d+$') { $secs = [int]$job[0] }
  if ($job.Count -ge 2) { $out = $job[1] }
  if ($job.Count -ge 3 -and $job[2] -ne '-') { $scenario = Join-Path $repo $job[2] }
  $config = Join-Path $repo 'sdkconfig'; $own = @()
  $asis = $job.Count -ge 4 -and $job[3] -eq '='
  if ($job.Count -ge 4 -and -not $asis) {
    $config = Join-Path $root ('sdkconfig.' + $job[3])
    if (-not (Test-Path $config)) { Say "FAILED: missing $config"; continue }
    $own = @('-B', (Join-Path $repo ('build\fw-' + $job[3])), '-D', ('SDKCONFIG=' + ($config -replace '\\', '/')))
  }
  $outPath = Join-Path $repo $out
  $base = [System.IO.Path]::ChangeExtension($outPath, $null).TrimEnd('.')

  if (-not $asis) {
    Say 'BUILD: start'
    & $py $idfpy @own build 2>&1 | Tee-Object -FilePath "$base-build.txt"
    if ($LASTEXITCODE -ne 0) { Say "FAILED: build (see $base-build.txt)"; continue }
    Copy-Item $config "$base-sdkconfig.txt" -Force
    Say 'BUILD: ok'
  }
  if ($secs -eq 0) { Say 'BUILD-ONLY: done (seconds = 0, no flash)'; continue }

  $ports = [System.IO.Ports.SerialPort]::GetPortNames()
  Say ('PORTS: ' + ($ports -join ','))
  if ($ports -contains 'COM4') { $port = 'COM4' } elseif ($ports.Count -eq 1) { $port = $ports[0] } else { Say 'FAILED: need COM4 or exactly one serial port'; continue }

  if (-not $asis) {
    Say "FLASH: start on $port"
    & $py $idfpy @own -p $port flash 2>&1 | Tee-Object -FilePath "$base-flash.txt"
    if ($LASTEXITCODE -ne 0) { Say 'FAILED: flash (close other serial monitors)'; continue }
    Say 'FLASH: ok'
  }

  if ($scenario -like '*.py') {
    Say "SCRIPT: $($job[2]) to $out"
    & $py -B $scenario --port $port --seconds $secs --output $outPath
  } elseif ($scenario) {
    Say "SCENARIO: $($job[2]) for $secs s to $out (watch the LED and listen)"
    & $py (Join-Path $repo 'tools\serial_scenario.py') --port $port --scenario $scenario --seconds $secs --output $outPath
  } else {
    Say "CAPTURE: $secs s to $out"
    & $py (Join-Path $repo 'tools\capture_serial.py') --port $port --seconds $secs --output $outPath --usb-jtag
  }
  if ($LASTEXITCODE -eq 0) { Say 'CAPTURE: done' } else { Say 'FAILED: capture' }
}
