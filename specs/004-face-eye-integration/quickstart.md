# Quickstart: feature 004 trên bàn thử

Thiết bị chỉ hỗ trợ, không thay thế việc nghỉ ngơi; chưa kiểm chứng khi lái xe (D-012).

## Chuẩn bị
- Board ESP32-S3 N16R8 + OV3660, loa GPIO2 qua 200 Ω, LED GPIO3 (feature 002). Cáp USB vào cổng COM4
  (USB Serial/JTAG).
- Camera ngang hoặc thấp hơn tầm mắt, mặt ở giữa khung, cách 40–60 cm, đủ sáng ban ngày. Không cầm vật che mặt.

## Chạy
1. Mở `tools/board_run.bat` và để cửa sổ chạy.
2. Bản thường, 125 s: ghi `125 reports/004-detect/<tên>.log` vào `build/board-run/go.flag`.
3. Kịch bản người thử (US1): `130 reports/004-detect/03-us1.log tools/scenarios/detect_us1.txt`. Màn hình in
   hướng dẫn (mở, nhắm 4 giây...) theo lịch; board tự cảnh báo bằng còi.
4. Chế độ có nhãn (US3): build với `CONFIG_BRINGUP_DETECT_EVAL=y`; board tự phát tín hiệu loa (1 bíp mở, 2 bíp
   nhắm).
5. Chấm: `python tools/check_detect_log.py <log>` và `python tools/check_alert_log.py <log>`.

## Không làm
- Không bật chế độ chẩn đoán có ảnh của spike (D-016 đã đóng). Không commit log có ảnh hay thư mục `testdata/`.
