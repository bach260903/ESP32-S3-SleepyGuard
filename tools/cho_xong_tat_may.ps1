# Night work: keep the PC awake until the work is done, then shut it down (asked for by the user).
# Started by tools\cho_xong_tat_may.bat. While this window is open:
#  - Windows does not go to sleep by itself (a request of this process only, no setting is changed);
#  - build\board-run\shutdown.flag  -> normal shutdown after 90 s; an app with unsaved work holds it, nothing is
#    closed by force;
#  - build\board-run\heartbeat.txt older than 150 min and nobody at the PC for 30 min -> the same, so the
#    PC does not run all night for nothing when the work was cut off;
#  - build\board-run\cancel.flag or closing this window -> no shutdown. ASCII only.
$ErrorActionPreference = 'Continue'
$root = Join-Path (Split-Path -Parent $PSScriptRoot) 'build\board-run'
New-Item -ItemType Directory -Force -Path $root | Out-Null
$log = Join-Path $root 'night.txt'
function Say($m) { $l = ('{0:HH:mm:ss} {1}' -f (Get-Date), $m); Add-Content -Path $log -Value $l; Write-Host $l }
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class NightPc {
  [StructLayout(LayoutKind.Sequential)] struct LastInput { public uint cbSize; public uint dwTime; }
  [DllImport("kernel32.dll")] static extern uint SetThreadExecutionState(uint flags);
  [DllImport("user32.dll")] static extern bool GetLastInputInfo(ref LastInput p);
  public static uint KeepAwake() { return SetThreadExecutionState(0x80000001u); }
  public static uint IdleSeconds() {
    LastInput l = new LastInput(); l.cbSize = 8;
    if (!GetLastInputInfo(ref l)) return 0;
    return unchecked((uint)Environment.TickCount - l.dwTime) / 1000;
  }
}
'@
foreach ($f in 'shutdown.flag', 'cancel.flag') { Remove-Item (Join-Path $root $f) -ErrorAction SilentlyContinue }
$hb = Join-Path $root 'heartbeat.txt'
Set-Content -Path $hb -Value 'start'
$ok = [NightPc]::KeepAwake()
Say ('NIGHT: waiting for the work to finish, keep-awake ' + $(if ($ok -ne 0) { 'on' } else { 'FAILED' }))
Write-Host ''
Write-Host 'May se TU TAT khi Claude lam xong. Dong cua so nay neu KHONG muon tat may.'
$why = $null
while (-not $why) {
  Start-Sleep -Seconds 5
  if (Test-Path (Join-Path $root 'cancel.flag')) { Say 'NIGHT: cancelled, no shutdown'; exit 0 }
  if (Test-Path (Join-Path $root 'shutdown.flag')) { $why = 'work done' }
  elseif (Test-Path $hb) {
    $age = ((Get-Date) - (Get-Item $hb).LastWriteTime).TotalMinutes
    if ($age -gt 150 -and [NightPc]::IdleSeconds() -gt 1800) { $why = ('no sign of work for {0:N0} min' -f $age) }
  }
}
Say ('NIGHT: shutdown in 90 s, ' + $why)
Remove-Item (Join-Path $root 'shutdown.flag') -ErrorAction SilentlyContinue
Write-Host ''
Write-Host 'Claude da lam xong viec dem nay. May tat sau 90 giay. Dong cua so nay neu KHONG muon tat may.'
for ($i = 0; $i -lt 18; $i++) {
  Start-Sleep -Seconds 5
  if (Test-Path (Join-Path $root 'cancel.flag')) { Say 'NIGHT: cancelled, no shutdown'; exit 0 }
}
Say 'NIGHT: shutdown now'
shutdown.exe /s /t 0 # a time above 0 would imply /f, which throws unsaved work away
