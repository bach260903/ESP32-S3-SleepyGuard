# 006: mô hình ngáp bản đầu (2026-12-22)

Huấn luyện trên PC bằng `spikes/006-yawn/training/train_yawn.bat`, chưa có YawDD và chưa có ảnh từ board.

| Nguồn (ảnh tạo sinh) | Huấn luyện | Chọn mô hình | Kiểm tra |
|---|---|---|---|
| c3rl/yawning-people (1.852 ngáp, 953 không) | 1.938 | 444 | 423 |
| closed-open-eyes (không ngáp) | 8.382 | 1.814 | 1.776 |

- Mô hình int8, 60.465 tham số, 69.840 byte. Trên tập kiểm tra ở ngưỡng 0,6: nhận 277/277 ảnh ngáp; 1.921/1.922 ảnh
  không ngáp đọc đúng.
- Trên board (`build/board-run/b006-smoke-yawn-model.log`): 4 mẫu tự kiểm tra lệch 0,000 so với PC; 5,3–5,4 ms mỗi lần;
  khoảng 14–18 khung/giây; build 0 cảnh báo.

**Giới hạn:** tập kiểm tra dễ hơn thực tế. Mọi ảnh là ảnh tạo sinh; ảnh có độ mở miệng ở khoảng giữa (0,35–0,5) đã bị
loại; không có người đang nói. Kết quả này chưa chứng minh SC-003: cần bài thử có nhãn trên board
(`tools/scenarios/yawn_eval.txt`, `tools/check_yawn_log.py`) và YawDD.
