# Tasks: Feature 011 – tự bắt đầu canh (D-034), chưa chắc thì chờ (D-035)

- [x] T001 `tools/read_trips.py`, `tools/doc_chuyen_di.bat`: đọc máy ghi chuyến mà không khởi động lại board; tìm ra 5/5 lần hiệu chỉnh hỏng.
- [x] T002 `components/eye_calib/eye_auto.c`: bắt đầu tự động, mức mắt mở chạy theo thời gian; `test_eye_auto.c`.
- [x] T003 `eye_decision_adjust`: đổi ngưỡng giữa chừng mà không mất lần nhắm; `eye_calib`: ngưỡng 60 %, hỏng 3 lượt thì giữ mức cũ;
  `posture_gate`: người lái ngồi lên gần hơn không phải người lạ. Test PC.
- [x] T004 `main/detect_service.c`, bản đo có nhãn, `tools/replay_eval_log.c`: dùng cùng một cách. Test cả chuỗi (`test_start`), cài lỗi vào mã:
  40/40 chỗ đều bị test bắt.
- [x] T005 Chạy lại 10 log có nhãn và 6 chuyến đã ghi (SC-002).
- [x] T006 Trang xem trực tiếp, README, kịch bản nghe bíp và thử nút.
- [x] T007 Board: dựng 0 cảnh báo, tự bắt đầu với người ngồi thật (SC-003).
- [x] T008 Đọc lại máy ghi chuyến sau một buổi ngồi bình thường (SC-004): **không đạt**, 12 lần báo nhầm trong 16,5 phút khi ngả lưng ra sau.
- [ ] T009 Người dùng thử nhắm mắt 2 giây: có kính, không kính, ngày, tối (SC-005). *Ban ngày 24/12: báo đủ 9/9. Còn buổi tối và không kính.*
- [x] T010 `tools/live_log.py`: ghi số đọc từng khung mà không khởi động lại board; tìm ra vì sao (mắt nhỏ, hai mắt lệch nhau, nhảy từng khung).
- [x] T011 D-035: `eye_decision` (trung bình của lần nhắm, giữ 2,5 giây khi chưa chắc, một mốc thời gian chung với D-020), `eye_auto` (mức chắc),
  `detect_service`, bản đo có nhãn, bản chạy lại log. Test PC; 51 lỗi cài vào, bắt được 48, ba lỗi còn lại không đổi hành vi.
- [x] T012 `tests/host/sim_drives.c`: lái giả lập; 600.000 giấc ngủ ngẫu nhiên không lần nào bị chặn hẳn.
- [x] T013 Trang xem trực tiếp: báo "chưa chắc, đang chờ"; đọc kém mà mặt ở xa thì khuyên đặt camera gần hơn.
- [x] T014 Board: 15 phút có người ngồi với bản đầu (2 lần báo, một do lỗi, đã sửa); bản cuối dựng sạch và chạy.
- [x] T015 Đọc lại máy ghi chuyến sau một buổi ngồi bình thường với bản cuối (SC-004): **chưa đạt**, 7 lần trong 17,4 phút, dồn vào 4 phút lúc camera vừa
  bị xoay và người dùng cúi tìm nút (`reports/011-auto-start/03-morning-test.md`).
- [ ] T016 Đo lại SC-004 với camera đặt cố định, ngẩng đúng, board khởi động lại sau khi đặt.
