# Tasks: Feature 011 – tự bắt đầu canh (D-034)

- [x] T001 `tools/read_trips.py`, `tools/doc_chuyen_di.bat`: đọc máy ghi chuyến mà không khởi động lại board; tìm ra 5/5 lần hiệu chỉnh hỏng.
- [x] T002 `components/eye_calib/eye_auto.c`: bắt đầu tự động, mức mắt mở chạy theo thời gian; `test_eye_auto.c`.
- [x] T003 `eye_decision_adjust`: đổi ngưỡng giữa chừng mà không mất lần nhắm; `eye_calib`: ngưỡng 60 %, hỏng 3 lượt thì giữ mức cũ;
  `posture_gate`: người lái ngồi lên gần hơn không phải người lạ. Test PC.
- [x] T004 `main/detect_service.c`, bản đo có nhãn, `tools/replay_eval_log.c`: dùng cùng một cách. Test cả chuỗi (`test_start`), cài lỗi vào mã:
  40/40 chỗ đều bị test bắt.
- [x] T005 Chạy lại 10 log có nhãn và 6 chuyến đã ghi (SC-002).
- [x] T006 Trang xem trực tiếp, README, kịch bản nghe bíp và thử nút.
- [x] T007 Board: dựng 0 cảnh báo, tự bắt đầu với người ngồi thật (SC-003).
- [ ] T008 Đọc lại máy ghi chuyến sau một buổi ngồi bình thường (SC-004).
- [ ] T009 Người dùng thử nhắm mắt 2 giây: có kính, không kính, ngày, tối (SC-005).
