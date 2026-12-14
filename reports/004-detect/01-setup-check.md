# T001 check: build setup for ESP-DL, no regression (2026-12-14 20:51)

Changes: `main/idf_component.yml` adds `espressif/human_face_detect ==0.5.3` (pulls esp-dl, dl_fft,
esp_new_jpeg; `dependencies.lock` updated). New `partitions.csv` (factory app 6 MB). `sdkconfig.defaults`
and the local `sdkconfig` take the settings spike 003 measured (research R5): PSRAM malloc, `SPIRAM_RODATA`,
data cache 64 KB / 8 way / 64 B lines, `-O2`, main task stack 16 KB, face models in flash rodata. The console
stays on USB Serial/JTAG (now also in `sdkconfig.defaults`, which still said UART). Copy mode (D-017) is kept.
No AI code runs yet: this run proves the new build settings do not break features 001 and 002.

| Check | Result |
| --- | --- |
| Build | PASS, 0 warnings; app 0x51be0 bytes, 95% of the 6 MB partition free |
| Camera (125 s, `tools/check_final_log.py`) | FINAL_LOG PASS: 24 FRAME_REPORT, 2672 valid, 0 invalid, 21.57-22.21 fps, 0 warnings/errors |
| Camera clock | `psram_dma=0`, `div_num=8` (20 MHz), timing preset unchanged |
| Alert (`tools/check_alert_log.py --min-frame-reports 23`) | ALERT_CHECK PASS: loop gap 20 ms, 0 dropped lines, no beep |
| Heap after camera init | PSRAM free 8.0 MB, internal free 261 KB |

Files: `01-setup-125s.log`, `-build.txt`, `-flash.txt`, `-sdkconfig.txt`.
