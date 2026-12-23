# Feature 010: reads the trips recorded by the board and sums them up, started by a double-click on doc_chuyen_di.bat.
# The board is not flashed and not restarted. Numbers only. ASCII only.
$repo = Split-Path -Parent $PSScriptRoot
$root = Join-Path $repo 'build\board-run'
$py   = 'C:\Users\Asus\.espressif\python_env\idf5.5_py3.14_env\Scripts\python.exe'
New-Item -ItemType Directory -Force -Path $root | Out-Null

$ports = @([System.IO.Ports.SerialPort]::GetPortNames())
if ($ports -contains 'COM4') { $port = 'COM4' }
elseif ($ports.Count -eq 1) { $port = $ports[0] }
else { Write-Host 'Khong thay board. Cam cap USB cua board vao may tinh roi bam lai.'; exit 1 }

$log = Join-Path $root ('chuyen-di-' + (Get-Date -Format 'yyyyMMdd-HHmm') + '.log')
Write-Host 'Dang doc so lieu board da ghi (chi co so, khong co hinh)...'
& $py -B (Join-Path $repo 'tools\read_trips.py') --port $port --output $log
Write-Host ''
if ($LASTEXITCODE -eq 0) { Write-Host 'Xong. Nhan Claude "da doc chuyen di" de xem ky hon.' }
else { Write-Host 'Chua doc duoc. Xem dong bao loi o tren.' }
