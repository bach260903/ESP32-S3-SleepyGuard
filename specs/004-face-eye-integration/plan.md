# Implementation Plan: Nhận diện mặt và mắt trên thiết bị, nối vào cảnh báo

**Branch**: `feature/004-face-eye-integration` | **Date**: 2026-12-14 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/004-face-eye-integration/spec.md`

## Summary

Chuyển pipeline của spike 003 vào firmware chính. Camera worker gọi một bộ phân tích khung (tìm mặt ESP-DL
MSR+MNP có bám mặt, cắt ô mắt, CNN mắt v2 int8) trước khi trả framebuffer. Kết quả là số, không có ảnh, đi
theo sự kiện khung tới supervisor. Một logic thuần `eye_decision` (có test PC) biến chuỗi kết quả thành quan
sát MỞ / NHẮM / KHÔNG THẤY MẶT / LỖI CAMERA cho bộ cảnh báo của feature 002. Logic cảnh báo thêm mẫu "mất mặt
sau khi nhắm" (D-018). Thêm chế độ thử có nhãn để đo độ chính xác.

## Technical Context

**Language/Version**: C (ESP-IDF v5.5.2) và C++17 cho phần ESP-DL; host GCC cho logic thuần.
**Primary Dependencies**: espressif/esp32-camera 2.1.9, espressif/human_face_detect 0.5.3 (kéo theo esp-dl
3.3.x), mô hình mắt `eye_state_v2.espdl` (spike 003, dữ liệu công khai).
**Storage**: mô hình nhúng trong flash (rodata, chép sang PSRAM khi chạy); không lưu ảnh.
**Testing**: assertion PC cho `eye_decision` và `alert_logic`; board: kịch bản có nhãn với người thử, bài
125 s, giả lập khung vỡ và lỗi nạp mô hình.
**Target Platform**: ESP32-S3 N16R8 + OV3660, camera copy mode XCLK 20 MHz (D-017).
**Performance Goals**: ≥ 10 khung/giây xử lý khi có mặt (spike: 13,5 với hai mô hình mắt); vòng cảnh báo không
trễ quá 60 ms; tự kiểm tra mô hình xong trong 2 s sau khởi động.
**Constraints**: không lưu/gửi ảnh (D-009); camera không vỡ khung khi AI chạy (D-017); phân tích không chặn
bộ cảnh báo (D-015); bộ nhớ trong còn đủ cho driver camera (bộ đệm DMA copy mode).
**Scale/Scope**: một camera, một tài xế, ban ngày, bàn thử.

## Constitution Check

| Nguyên tắc | Gate trước thiết kế | Gate sau thiết kế |
| --- | --- | --- |
| I Cảnh báo độc lập | Phân tích chạy trong camera worker; bộ cảnh báo có task riêng ưu tiên cao hơn | PASS: quan sát qua hàng đợi không chặn |
| II Lỗi camera tường minh | Khung vỡ kéo dài và lỗi mô hình phải báo | PASS: mã `FRAME_GARBLED`, `DETECTOR_INIT` vào mẫu lỗi 002 |
| III Test PC và board | `eye_decision`, D-018 có test đỏ trước | PASS: thêm test host; mọi story có bằng chứng board |
| IV Ngưỡng một nơi, hai mức, giới hạn còi | Ngưỡng mắt, chờ mất mặt, khung vỡ ở `bringup_config.h` | PASS |
| V Không lưu ảnh | Chỉ số liệu rời khỏi worker | PASS: không có đường in ảnh trong firmware chính |
| VI Phạm vi | Ban ngày, USB, bàn thử | PASS |
| VII Feature nhỏ, quyết định ghi lại | D-018 đã ghi; plan chia story | PASS |
| D-017 camera có tải | Kiểm khung vỡ khi AI chạy | PASS: `frame_broken` trên mọi khung |

## Project Structure

### Documentation (this feature)

```text
specs/004-face-eye-integration/
├── spec.md, plan.md, research.md, data-model.md, quickstart.md, tasks.md
├── contracts/serial.md
└── checklists/requirements.md
reports/004-detect/            # log, chấm tự động, kiểm tra từng checkpoint
```

### Source Code (repository root)

```text
components/
├── eye_decision/               # mới, C thuần: ngưỡng, hysteresis, chờ mất mặt, chuỗi khung vỡ
├── alert_logic/                # sửa: mẫu "mất mặt sau khi nhắm" (D-018)
├── face_eye/                   # mới, C++: tìm mặt + bám mặt + CNN mắt + kiểm khung vỡ (port spike 003)
│   └── models/eye_state_v2.espdl, eye_state_v2_testvec.h
└── board_io/bringup_camera.c   # sửa: gọi bộ phân tích trước khi trả framebuffer
main/
├── bringup_main.c              # sửa: nạp mô hình, đưa kết quả qua eye_decision vào alert_service
├── detect_eval.c               # mới: chế độ thử có nhãn (Kconfig, tắt trong bản thường)
├── bringup_config.h, board_pins.h, Kconfig.projbuild, idf_component.yml
partitions.csv                  # mới: app 6 MB (mô hình ESP-DL)
sdkconfig.defaults              # cache, tối ưu, mô hình mặt trong flash
tests/host/test_eye_decision.c, test_alert_logic.c
tools/check_detect_log.py, tools/scenarios/*
```

**Structure Decision**: `board_io` không phụ thuộc ESP-DL: camera worker chỉ gọi một con trỏ hàm phân tích do
`main` đăng ký. `face_eye` gói toàn bộ ESP-DL. `eye_decision` và `alert_logic` là C thuần để test trên PC.

## Design notes

- **Chỗ chạy AI:** ngay trong camera worker, giữa `esp_camera_fb_get` và `esp_camera_fb_return`, như spike.
  Copy mode cho phép giữ framebuffer trong lúc phân tích; khung tràn bị driver bỏ (FB-OVF), không bị xé.
  Stack worker tăng cho ESP-DL. Supervisor vẫn nhận một sự kiện mỗi khung, giờ có thêm kết quả phân tích.
- **Phục hồi camera:** worker cũ dừng thì bộ bám mặt được đặt lại; mô hình nạp một lần lúc khởi động và
  dùng lại qua các lần khởi tạo lại camera.
- **Quyết định mắt:** p(nhắm) trung bình hai mắt; nhắm khi ≥ 0,80, mở khi < 0,70 (trễ 0,10). Chỉ gửi quan sát
  khi trạng thái đổi. Mắt không đọc được hoặc mất mặt dưới 2 s: giữ trạng thái cũ.
- **Khung vỡ:** dùng cùng phép kiểm của spike (nhảy độ sáng theo hàng, sai khác lớn với khung trước). Khung vỡ
  bị bỏ. Từ 5 khung vỡ liên tiếp trở lên thì báo `CAMERA_FAULT code=FRAME_GARBLED`; hết vỡ 1 s thì
  `CAMERA_RECOVERED`.
- **Lỗi mô hình:** nạp hoặc tự kiểm tra thất bại thì báo `CAMERA_FAULT code=DETECTOR_INIT` ngay khi khởi động.
  Camera vẫn chạy để supervisor tiếp tục báo cáo khung.
- **D-018:** NO_FACE trong lúc NGHI NGỜ/BÁO ĐỘNG đặt cờ; sau 5 s vẫn NO_FACE thì phát mẫu 500 ms bật / 500 ms
  tắt (khác 100/1000, 200/200 và 3 xung lỗi), tối đa 1 phút; quan sát nào khác thì kết thúc mẫu.
- **Chế độ thử có nhãn:** bật bằng Kconfig, không khởi động `alert_service`. Loa phát tín hiệu báo trước
  (1 bíp mở, 2 bíp nhắm) và log số liệu từng khung. PC chấm bằng `tools/check_detect_log.py`.
