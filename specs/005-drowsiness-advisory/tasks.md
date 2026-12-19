# Tasks: Feature 005 – đánh giá buồn ngủ theo thống kê (D-021)

- [x] T001 Tổng hợp nghiên cứu sinh học và hành vi lái (agent riêng): `research.md`.
- [x] T002 Kiểm tra quy tắc "cả hai mắt cùng nhắm" trên 4 log có nhãn: không tốt hơn trung bình hai mắt, giữ nguyên
  (`reports/005-drowsy/01-check.md`).
- [x] T003 Viết test đỏ `tests/host/test_drowsy_monitor.c`; cài `components/drowsy_monitor`; test xanh (ASan/UBSan).
- [x] T004 `alert_logic`: tiếng REST1/REST2, báo động dày lên sau 3 giây (test đỏ rồi xanh).
- [x] T005 Nối vào `detect_service` (log `DROWSY_ADVICE`, `DROWSY_STATE`), bản thử (`EVAL_DROWSY`) và
  `tools/replay_eval_log.c`.
- [x] T006 Build bản thường và bản thử 0 cảnh báo; chạy thử board không có người (khởi động, không lỗi).
- [x] T007 Review độc lập phần logic an toàn (agent riêng), sửa các điểm tìm được.
- [ ] T008 Board có người: hiệu chỉnh, ngồi tỉnh 5 phút (không có tiếng khuyên nghỉ), rồi nhắm mắt 2 lần ≥ 2 giây
  (REST1 sau lần 1, REST2 sau lần 2; báo động dày lên nếu nhắm quá 3 giây).
- [ ] T009 Chạy thật 20–30 phút ban ngày (SC-004), chỉnh ngưỡng theo số liệu.
- [ ] T010 Hạ ngưỡng báo động khi đã ở bậc 1/2 (Euro NCAP), nếu T009 cho thấy cần.
