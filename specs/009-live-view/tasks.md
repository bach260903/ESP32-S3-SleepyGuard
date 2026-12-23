# Tasks: Feature 009 – xem trực tiếp (D-029)

- [x] T001 `alert_service`: lệnh `LIVE ON` (60 giây) và `LIVE OFF`; `detect_service`: dòng `LIVE` khoảng 10 lần mỗi giây.
- [x] T002 Test PC: báo động như thường khi đang xem (`test_detect_service.c`, `test_live`).
- [x] T003 Trang `tools/xem_truc_tiep.html`; kiểm tra bằng ảnh chụp ở các trạng thái, và bằng một cổng USB giả (dòng bị cắt vụn,
  gửi lệnh, rút cáp).
- [x] T004 Board: `tools/scenarios/live_check.txt` (SC-002), rồi cho trang đọc lại dòng thật (SC-003):
  `reports/009-live-view/01-live-check.md`.
- [ ] T005 Người dùng thử với board thật (SC-004).
