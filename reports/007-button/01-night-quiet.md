# 007: chạy thử ban đêm không người, loa tắt (2026-12-22 23:37)

Bản thường + `CONFIG_BRINGUP_SILENT_BENCH=y`, kịch bản `tools/scenarios/night_quiet.txt`, 60 giây.

- Build 0 cảnh báo. `BUTTON_READY gpio=0 hold_ms=2000 result=ok`. Mô hình mắt và miệng tự kiểm tra lệch 0,000.
- `tools/check_alert_log.py`: PASS toàn bộ (nghi ngờ 751–759 ms, báo động 1.511–1.519 ms, im sau ACK / mở mắt 0–1 ms,
  mẫu mất mặt sau 5.003 ms, vòng lặp còi không trễ quá 21 ms, 0 dòng log rơi).
- Độ dài từng tiếng bíp (ms, đo từ log `ALERT_OUTPUT`) khớp bảng D-023:
  mở mắt 301; nhắm mắt 199 + 200; xong 207 + 200 + 200; hỏng 1.009; bậc 1 hai nhóm 2 × 120; bậc 2 ba nhóm 4 × 100;
  mất mặt sau khi nhắm 2 × 400; lỗi camera 3 × 100.
- `CALIBRATE` khi không có ai: hiệu chỉnh chờ mặt, không ảnh hưởng còi.

Chưa thử: nhấn nút thật và nghe bằng tai (cần người, `tools/scenarios/button_check.txt`, `beep_check.txt`).
