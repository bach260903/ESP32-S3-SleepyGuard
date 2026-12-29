# Feature 008, T008: the run with glasses, started by a double-click on do_mat_kinh.bat, nobody else needed.
# Flashes the measuring firmware (both eye models, with and without face zoom, numbers only, no pictures), records about
# 3.5 minutes, flashes the normal firmware back and shows the result. ASCII only.
$repo = Split-Path -Parent $PSScriptRoot
$root = Join-Path $repo 'build\board-run'
$py   = 'C:\Users\Asus\.espressif\python_env\idf5.5_py3.14_env\Scripts\python.exe'
function Line($t) { Write-Host $t }

if (-not (Test-Path (Join-Path $root 'sdkconfig.glasses'))) { Line 'Thieu tep build\board-run\sdkconfig.glasses. Can tao lai tep nay.'; exit 1 }

# only one window may use the board: ask a waiting board_run window to close
function Runners { @(Get-CimInstance Win32_Process -Filter "Name='powershell.exe'" | Where-Object { $_.CommandLine -match 'board_run\.ps1' }).Length }
if ((Runners) -gt 0) {
  Line 'Dang dong cua so board_run cu...'
  Set-Content -Path (Join-Path $root 'done.flag') -Value 'x' -Encoding ASCII
  for ($i = 0; $i -lt 15 -and (Runners) -gt 0; $i++) { Start-Sleep -Seconds 1 }
  Remove-Item (Join-Path $root 'done.flag') -ErrorAction SilentlyContinue
  if ((Runners) -gt 0) { Line 'Cua so board_run dang ban do. Doi no xong roi bam lai tep nay.'; exit 1 }
}

$log = 'build/board-run/glasses-' + (Get-Date -Format 'yyyyMMdd-HHmm') + '.log'
$jobs = @("210 $log tools/scenarios/poses_eval.txt glasses", '20 build/board-run/normal-after-glasses.log')
Set-Content -Path (Join-Path $root 'next.flag') -Value $jobs -Encoding ASCII

Line ''
Line '=================================================================='
Line ' DO MAT DEO KINH, khoang 3 phut ruoi. Board chi gui so, khong co anh.'
Line ''
Line ' 1. Dong trang xem truc tiep neu dang noi voi board.'
Line ' 2. Ngoi truoc camera nhu khi lai xe, DEO KINH, nhin thang camera.'
Line ' 3. Doi khoang 1 phut cho may nap. Nghe bip thi lam theo:'
Line '       1 bip = MO mat, nhin camera'
Line '       2 bip = NHAM HAN mat, giu den khi nghe bip tiep'
Line '       3 bip = DOC man hinh nay roi lam tu the moi'
Line ' 4. Xong thi may tu nap lai ban thuong va hien ket qua o day.'
Line '=================================================================='
Line ''

& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'board_run.ps1') -Once

$full = Join-Path $repo $log
Line ''
if (Test-Path $full) {
  $result = $full -replace '\.log$', '-result.txt'
  & $py -B (Join-Path $repo 'tools\compare_eye_models.py') $full 2>&1 | Tee-Object -FilePath $result
  Line ''
  Line "Ket qua: $result"
  Line 'Xong. Ket qua nam trong build\board-run.'
} else {
  Line 'Khong do duoc. Xem dong FAILED o tren, roi thu lai.'
}
