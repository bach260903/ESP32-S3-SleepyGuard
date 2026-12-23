# Tasks: Feature 006 – phát hiện ngáp, quy luật tiếng bíp, dữ liệu từ camera này (D-022 – D-024)

- [x] T001 `components/yawn_detect` (cái ngáp từ xác suất) với test PC đỏ/xanh.
- [x] T002 `face_eye` thêm MouthCnn tuỳ chọn; `detect_service` đưa cái ngáp vào D-021; bản thử có nhãn kiểu YAWN.
- [x] T003 `drowsy_monitor`: đếm ngáp (3 trong 15 phút là lý do bậc 1); test PC.
- [x] T004 Script huấn luyện `spikes/006-yawn/training/train_yawn.{py,ps1,bat}` (YawDD + c3rl/yawning-people,
  YuNet + MediaPipe, int8 esp-ppq, test vector).
- [x] T005 (bỏ) Giọng nói: đã làm và test PC, người dùng bỏ trước khi thử board; mã không commit.
- [x] T006 `alert_logic`: tiếng nhắc theo nhóm (D-023), pha mất mặt chỉ 2 nhóm bíp; test PC đỏ trên bản 005, xanh,
  ASan/UBSan; toàn bộ test PC xanh trên máy người dùng.
- [ ] T007 Build bản thường và bản thử 0 cảnh báo; board: nghe các tiếng nhắc và pha mất mặt (SC-002).
- [ ] T008 Người dùng tải YawDD → `train_yawn.bat` → kiểm tra báo cáo (SC-003 phần PC) → build với mô hình.
- [x] T009 Bài thử có nhãn kiểu YAWN trên board (SC-003 phần board): lượt 1 đạt 3/3, 0 nhầm
  (`reports/006-yawn/02-yawn-run1.md`).
- [x] T010 D-024: hàm cắt chung `crop_gray.hpp` (giống hệt ô cũ, đã so trên PC); bản thử kiểu CAPTURE gửi ô 48×48
  có nhãn; `serial_scenario.py` hiện các bước của board; `tools/crops_from_log.py` (test PC); `train_eye.py` và
  `train_yawn.py` nhận `--board`; `train_eye_board.bat`.
- [x] T011 Build bản CAPTURE; lượt chụp đầu (2026-12-22 22:49, có kính, tối, đèn sáng): 502 ô mắt (128 nhắm), 308 ô miệng
  (57 há to), 0 dòng cắt.
- [ ] T012 Thêm lượt chụp: có kính / không kính, ngày / tối, trong xe; huấn luyện mắt (SC-004) và ngáp; thử trên
  board trước khi thay mô hình; xoá log và `.npz`.
- [x] T013 Sửa huấn luyện ngáp (2026-12-22): MediaPipe ghim 0.10.21 trong `venv-mp` riêng (bản mới bỏ Face Mesh "solutions");
  tải đúng cấu trúc `images/yawning`, `images/notyawning` của c3rl (không có parquet); chạy được khi chưa có YawDD; tách
  `mouth_data.py` (dữ liệu) và `train_yawn.py` (huấn luyện, int8, test vector). Đã chạy thử cả quy trình với ngáp giả.
- [x] T014 Chạy `train_yawn.bat` trên PC (bản đầu, chưa có YawDD): `reports/006-yawn/01-train-synthetic.md`; mô hình đã vào
  firmware, tự kiểm tra trên board lệch 0,000. Bản thường, YAWN, CAPTURE đều build 0 cảnh báo.
- [ ] T015 Mắt nheo khi cười bị đọc là nhắm (báo động giả ở lượt 1): huấn luyện mắt với ô chụp từ board, gồm bước cười
  mắt vẫn mở; đo lại bằng bản YAWN.
- [x] T017 D-032: 55 cái ngáp đếm nhầm trong 21 phút ngồi làm việc bình thường (thấy nhờ máy ghi chuyến): cái ngáp phải nổi bật khỏi
  một cái miệng đang ngậm; test PC, giữ đủ năm cái ngáp có nhãn (`reports/006-yawn/03-restless-mouth.md`).
- [ ] T018 Xem lại số ngáp của một buổi ngồi bình thường sau D-032 bằng máy ghi chuyến.
- [x] T016 D-025: từ chối hiệu chỉnh khi mắt mở có trung vị > 0,35 (`open_high`); sau 3 lần hỏng lấy ngưỡng từ mức 90 % của
  mắt mở + 0,15 thay cho 0,80; test PC đỏ/xanh, chạy lại 7 log, build 0 cảnh báo.
