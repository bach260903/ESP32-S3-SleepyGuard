# 30 – Camera theo D-017 (copy mode, XCLK 20 MHz), firmware chính

Ngày: 2026-12-14. Board: ESP32-S3 N16R8 + OV3660, cổng COM4 (USB Serial/JTAG).

## Thay đổi
- `main/bringup_config.h`: `BRINGUP_CAMERA_XCLK_HZ` đổi từ 24 MHz (thực tế khoảng 26,667 MHz, bộ chia 6)
  sang 20 MHz (bộ chia 8, đúng 20 MHz). Thêm `BRINGUP_CAMERA_XCLK_DIV`.
- `components/board_io/bringup_camera.c` và `main/live_preview.c`: kiểm tra bộ chia và
  `sensor->xclk_freq_hz` dùng `BRINGUP_CAMERA_XCLK_DIV` thay cho số 6 viết cứng.
- `sdkconfig.defaults` và `sdkconfig`: tắt `CONFIG_CAMERA_PSRAM_DMA`. DMA camera ghi vào bộ đệm trong
  SRAM, task camera chép sang khung ảnh trong PSRAM (copy mode).
- Giữ nguyên preset cảm biến: PLL nhân 16, chia trước 2, chia PCLK 6, binning 0x31, HTS 2300, VTS 783.

## Bằng chứng
- Build: `30-d017-copy20-125s-build.txt`. Nạp: `30-d017-copy20-125s-flash.txt`. sdkconfig:
  `30-d017-copy20-125s-sdkconfig.txt`.
- Log 125 s: `30-d017-copy20-125s.log`. Kết quả `tools/check_final_log.py`:

```
boot_sequences=1
frame_reports=24 healthy_reports=True
valid_total=2685 invalid_total=0 fps_min=21.73 fps_max=22.21
warnings_errors=0 fault_scenarios=0
recovery_events=0 faults=0
FINAL_LOG PASS
```

- Log khởi động: `cam_hal: PSRAM DMA mode disabled`;
  `CAMERA_TIMING hts=2300 vts=783 xinc=31 yinc=31 psram_dma=0`;
  `CAMERA_CLOCK requested_xclk_hz=20000000 source_sel=3 div_num=8`. Không có `FB-OVF`.

## Nhận xét
- Tốc độ camera khi chưa chạy AI là 22,2 FPS, so với 29,6 FPS trước đây. Bù lại, ảnh không bị vỡ khi
  ESP-DL chạy (spike 003, D-017). Khi chạy cả bộ dò mặt và CNN mắt, spike đo được 13,5 FPS, ảnh sạch.
- Firmware chính chưa có AI nên bài này chưa kiểm tra được tình trạng tải. Phần đó kiểm lại ở tính năng
  nhận diện (spec 004), với bước đếm khung vỡ như spike.
