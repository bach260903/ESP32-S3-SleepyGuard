# Spike 003 driver: configure once, then build+flash+run each time go.flag appears.
# Build output and logs go to <repo>\build\face-eye-spike (git-ignored). ASCII only.
$ErrorActionPreference = 'Continue'
$here   = Split-Path -Parent $MyInvocation.MyCommand.Path
$proj   = Join-Path $here 'firmware'
$repo   = Split-Path -Parent (Split-Path -Parent $here)
$root   = Join-Path $repo 'build\face-eye-spike'
$bld    = Join-Path $root 'b'
New-Item -ItemType Directory -Force -Path $root | Out-Null
$status = Join-Path $root 'status.txt'
Remove-Item $status -ErrorAction SilentlyContinue
foreach ($f in 'go.flag', 'done.flag') { Remove-Item (Join-Path $root $f) -ErrorAction SilentlyContinue }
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

Say 'CONFIGURE: start (downloads components, needs internet)'
& $py $idfpy -C $proj -B $bld -DIDF_TARGET=esp32s3 "-DSDKCONFIG=$bld\sdkconfig" "-DSDKCONFIG_DEFAULTS=sdkconfig.defaults" reconfigure 2>&1 | Tee-Object -FilePath (Join-Path $root 'configure.log')
if ($LASTEXITCODE -ne 0) { Say 'FAILED: configure (see configure.log)' } else { Say 'CONFIGURE: ok' }

# First pass runs at once; later passes wait for go.flag (written by Claude) or done.flag.
$first = $true
while ($true) {
  if (-not $first) {
    Say 'WAIT: go.flag = build+flash+run, done.flag = exit'
    $cmd = $null
    for ($i = 0; $i -lt 1800 -and -not $cmd; $i++) {
      if (Test-Path (Join-Path $root 'done.flag')) { $cmd = 'done' }
      elseif (Test-Path (Join-Path $root 'go.flag')) { $cmd = 'go' }
      else { Start-Sleep -Seconds 2 }
    }
    if (-not $cmd -or $cmd -eq 'done') { Say 'EXIT'; break }
    Remove-Item (Join-Path $root 'go.flag') -ErrorAction SilentlyContinue
  }
  $first = $false

  Say 'BUILD: start'
  & $py $idfpy -C $proj -B $bld build 2>&1 | Tee-Object -FilePath (Join-Path $root 'build.log')
  if ($LASTEXITCODE -ne 0) { Say 'FAILED: build (see build.log)'; continue }
  Say 'BUILD: ok'

  $ports = [System.IO.Ports.SerialPort]::GetPortNames()
  Say ('PORTS: ' + ($ports -join ','))
  if ($ports -contains 'COM4') { $port = 'COM4' } elseif ($ports.Count -eq 1) { $port = $ports[0] } else { Say 'FAILED: need COM4 or exactly one serial port'; continue }

  Say "FLASH: start on $port"
  & $py $idfpy -C $proj -B $bld -p $port flash 2>&1 | Tee-Object -FilePath (Join-Path $root 'flash.log')
  if ($LASTEXITCODE -ne 0) { Say 'FAILED: flash (close other serial monitors)'; continue }
  Say 'FLASH: ok'

  Say 'RUN: sit in front of the camera and follow the cues in this window (about 4 minutes)'
  $out = Join-Path $root 'spike.log'
  $ok = $false
  for ($t = 1; $t -le 6; $t++) {
    & $py (Join-Path $proj 'capture.py') --port $port --seconds 420 --until SPIKE_DONE --output $out
    if ($LASTEXITCODE -eq 0) { $ok = $true; break }
    Start-Sleep -Seconds 2
  }
  if ($ok) { Say 'RUN: finished' } else { Say 'FAILED: could not open serial port' }
}
