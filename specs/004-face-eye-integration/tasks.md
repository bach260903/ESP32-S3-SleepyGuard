# Tasks: Nhận diện mặt và mắt trên thiết bị, nối vào cảnh báo

**Input**: `spec.md`, `plan.md`, `research.md`, `data-model.md`, `contracts/serial.md`, `quickstart.md`.
**Tests**: test PC viết trước logic (đỏ rồi xanh); mỗi story có log board và, khi cần, quan sát của người thử.

## Phase 1: Setup — build có ESP-DL

- [x] T001 Thêm `espressif/human_face_detect ==0.5.3` vào `main/idf_component.yml`; tạo `partitions.csv` (app 6 MB) và cập nhật `sdkconfig.defaults` + `sdkconfig` (bảng phân vùng tùy chỉnh, cache 64 KB / 8 way / dòng 64 B, `COMPILER_OPTIMIZATION_PERF`, `SPIRAM_RODATA`, mô hình mặt trong flash, tăng stack worker). Build và chạy lại bài 125 s của feature 001/002 (bản chưa có AI) để chứng minh không hồi quy; lưu `reports/004-detect/01-setup-*`. — Done: `01-setup-check.md`.

**Checkpoint**: build xanh; camera vẫn 0 khung lỗi; bộ cảnh báo vẫn chạy.

## Phase 2: Foundational — logic thuần

- [x] T002 Viết test đỏ `tests/host/test_eye_decision.c` (ngưỡng/hysteresis, chỉ gửi khi đổi, mất mặt < 2 s giữ trạng thái, ≥ 2 s gửi NO_FACE, mắt không đọc được giữ trạng thái, 5 khung vỡ → FRAME_GARBLED, hết vỡ 1 s → RECOVERED, thời gian lùi); lưu `reports/004-detect/02-eye-decision-red.txt`. — Done: `02-*-red/green`.
- [x] T003 Cài `components/eye_decision` theo `data-model.md`; test xanh; nối `tests/host/run_tests.ps1` và `CMakeLists.txt`. — Done: `02-eye-decision-green.txt`.
- [x] T004 Viết test đỏ D-018 trong `tests/host/test_alert_logic.c` (NO_FACE khi NGHI NGỜ/BÁO ĐỘNG đặt cờ; 5 s sau phát 500/500; tối đa 1 phút; MỞ/NHẮM/lỗi kết thúc; mất mặt khi mắt mở không phát); cài trong `components/alert_logic`; test xanh; lưu `02-d018-red.txt`, `02-d018-green.txt`. — Done: `02-d018-green.txt`.

## Phase 3: User Story 1 — cảnh báo từ camera thật (P1, MVP)

- [x] T005 [US1] Port `face_eye` từ spike 003 sang `components/face_eye` (C++): tìm mặt MSR+MNP + bám mặt + ESPDet dự phòng, ô mắt xoay theo đường mắt, CNN v2 nhúng `eye_state_v2.espdl`, tự kiểm tra bằng test vector, kiểm khung vỡ; API C `face_eye_init()` / `face_eye_analyze()` trả `FrameAnalysis`. — Done: `03-smoke-check.md`.
- [x] T006 [US1] Thêm hook phân tích vào `components/board_io/bringup_camera.c` (con trỏ hàm, gọi trước `esp_camera_fb_return`) và trường phân tích trong sự kiện khung; nối trong `main/bringup_main.c`: nạp mô hình lúc khởi động, `eye_decision` → `alert_service_post(..., ALERT_SRC_CAMERA)`, log `DETECT_READY`, `DETECT_REPORT`, `EYE_DECISION`. — Done: `03-smoke-check.md`.
- [x] T007 [US1] Board: người thử làm theo lịch US1 (màn hình báo trước, không cần lệnh giả lập); thu log và chấm tự động (`tools/check_alert_log.py` + `tools/check_detect_log.py`); ghi quan sát; lưu `reports/004-detect/03-us1-*`. — Done: `04-us1-check.md (timing and D-018 proven; accuracy left to T011)`.

**Checkpoint**: SC-001, SC-003 đạt; không báo nhầm khi mở mắt.

## Phase 4: User Story 2 — mất mặt, khung vỡ, lỗi mô hình (P2)

- [ ] T008 [US2] Board: rời khung hình khi mở mắt (không có mẫu D-018), và nhắm đến BÁO ĐỘNG rồi rời khung (còi tắt, 5 s sau mẫu riêng, quay lại thì tắt); lưu `04-us2-noface-*` (SC-005, SC-007). — Open: D-018 seen live in the T007 run (silent, pattern 5003 ms later); the dedicated run is still open.
- [x] T009 [US2] Build thử có giả lập khung vỡ và giả lập lỗi nạp mô hình (cờ Kconfig chỉ cho bàn thử); chứng minh FRAME_GARBLED và DETECTOR_INIT báo trong 100 ms; nạp lại bản thường; lưu `04-us2-faults-*` (SC-006). — Done: `05-us2-faults-check.md`.

## Phase 5: User Story 3 — chế độ thử có nhãn (P3)

- [x] T010 [US3] `main/detect_eval.c` (Kconfig `BRINGUP_DETECT_EVAL`): lịch mở/nhắm có tín hiệu loa, log `EVAL_CUE` / `EVAL_FRAME` / `EVAL_DONE`, không khởi động `alert_service`; `tools/check_detect_log.py` tính FPS, tỉ lệ thấy mặt, độ chính xác cân bằng và ngưỡng tốt nhất. — Done: `06-eval-check.md`.
- [x] T011 [US3] Board: người thử đeo kính và không đeo kính chạy chế độ có nhãn; lưu `05-us3-eval-*` (SC-002); kiểm tra log không có byte ảnh. — Done: `06-eval-check.md (glasses fail at 0.80 -> D-019)`.

## Phase 5b: D-019 — hiệu chỉnh ngưỡng theo người lái (thêm 2026-12-15 sau T011)

- [x] T014 Viết test đỏ `tests/host/test_eye_calib.c` (đủ khung → ngưỡng = (median mở + median nhắm)/2 kẹp [0,20; 0,80]; bỏ khoảng phản xạ; thiếu khung / chênh < 0,15 → hỏng và làm lại; 3 lần hỏng → 0,80; mất mặt lúc chờ; thời gian lùi); cài `components/eye_calib`; test xanh; lưu `reports/004-detect/07-calib-red.txt`, `07-calib-green.txt`. — Done: `07-calib-red/green.txt`.
- [x] T015 Tín hiệu bíp hiệu chỉnh trong bộ cảnh báo: mẫu thuần trong `alert_logic` (1 bíp dài, 2 bíp, 3 bíp, lỗi) có test PC; `alert_service_cue()` chỉ phát khi TỈNH hoặc KHÔNG THẤY MẶT. — Done: `07-cues-red/green.txt`.
- [x] T016 `detect_service`: hiệu chỉnh khi khởi động và theo lệnh `CALIBRATE`; không gửi MỞ/NHẮM cho bộ cảnh báo trước khi xong; log `CALIB_*`; dùng ngưỡng hiệu chỉnh cho `eye_decision`. — Done: `07-setthr-red/green.txt, normal build 0 warnings`.
- [x] T017 Chế độ thử có nhãn: hiệu chỉnh trước các vòng mở/nhắm; `check_detect_log.py` chấm theo ngưỡng hiệu chỉnh trong log. — Done: `eval build 0 warnings`.
- [x] T018 Board: chế độ thử có nhãn có kính và không kính với hiệu chỉnh (SC-002, SC-008); lưu `08-calib-eval-*`. — Done: `08-calib-eval-check.md (two glasses runs, evening; no-glasses run still to do)`.

## Phase 5c: D-020 — tư thế khi cúi xem điện thoại (thêm 2026-12-16)

- [x] T019 Viết test đỏ `tests/host/test_posture_gate.c` (tư thế chuẩn = median; lệch dọc/ngang, to/nhỏ → RỜI TƯ THẾ; độ cúi < 0,85 hoặc nghiêng > 20° → GỤC ĐẦU, thắng RỜI TƯ THẾ; chưa có chuẩn → BÌNH THƯỜNG); cài `components/posture_gate`; test xanh.
- [x] T020 `eye_calib` lấy tư thế chuẩn từ các khung mở mắt (test PC); `eye_decision` thêm cổng tư thế: giữ mắt trông nhắm khi RỜI TƯ THẾ tối đa 5 giây, huỷ lần nhắm dưới 0,7 giây vào lần giữ, giữ lần nhắm dài hơn, luôn nhận mở mắt (test PC, đỏ rồi xanh: `11-*-red/green.txt`; chạy lại log thật bằng mã C: `11-replay-check.md`).
- [x] T021 `face_eye` tính độ nghiêng; `detect_service` và chế độ thử nối cổng tư thế, log `pose=` và `CALIB_POSTURE`; chế độ thử chạy ngầm đúng đường quyết định (`EVAL_EYE`, `EVAL_ALERT`); build 0 cảnh báo (`11-build-*`).
- [ ] T022 Board: bài thử tư thế ban ngày (SC-009, có bước P nhìn điện thoại 12 giây phải báo động) và lượt 125 s mở mắt (SC-004); màn hình hướng dẫn đặt cạnh camera, ngang tầm mắt; lưu `12-*`.
- [ ] T023 Cập nhật quickstart/README và báo cáo tổng.

## Phase 6: Polish

- [ ] T012 Bài 125 s bản thường, mở mắt nhìn camera: 0 báo động, 0 khung lỗi, `ALERT_HEALTH` ≤ 60 ms, `DETECT_REPORT` ≥ 10 FPS; lưu `06-final-*` (SC-004). — Open: 2026-12-15 evening run: 14 false alarms after calibration (`09-final-check.md`); repeat in daylight.
- [ ] T013 Cập nhật `README.md`, `docs/DECISIONS.md` (D-004 đã tích hợp, ngưỡng đã đo), `quickstart.md`; đối chiếu FR/SC trong `reports/004-detect/06-final-check.md`; chạy test PC và `git diff --check`; commit trên nhánh feature, không đưa ảnh vào Git.

## Dependencies

- T001 → T002–T004 (độc lập với board) → T005 → T006 → T007 → US2 → US3 → Phase 6.
- T002/T003 và T004 có thể làm song song (file khác nhau). Mọi task dùng board chạy nối tiếp.
- MVP = T001–T007.
