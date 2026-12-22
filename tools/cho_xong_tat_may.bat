@echo off
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0cho_xong_tat_may.ps1"
timeout /t 5 >nul
