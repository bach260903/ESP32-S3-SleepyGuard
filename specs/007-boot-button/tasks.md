# Tasks: Feature 007 – nút BOOT (D-026)

- [x] T001 `components/button_logic`: lọc rung, nhấn, giữ, nhấn sẵn lúc khởi động; test PC.
- [x] T002 `drowsy_recalibrated`: giữ lịch sử chuyến đi, PERCLOS đếm lại; test PC đỏ (4 lỗi) / xanh.
- [x] T003 `main/button_service.c`, `alert_service_request_calibration`; `detect_service`: kết thúc báo động đang kêu khi
  hiệu chỉnh lại, mặt đọc được trong lúc hiệu chỉnh báo là OPEN.
- [x] T004 `tests/host/test_detect_service.c`: chạy mã thật của `detect_service.c` cùng các bộ quyết định và máy trạng thái
  còi; bản cũ hỏng 8 chỗ, bản mới xanh, cả ASan/UBSan.
- [x] T005 `BRINGUP_SILENT_BENCH`: bản thử ban đêm không kêu loa; kịch bản `tools/scenarios/night_quiet.txt`; board chạy đúng,
  `check_alert_log.py` PASS.
- [ ] T006 Thử nút thật với người dùng (SC-003): `tools/scenarios/button_check.txt`.
