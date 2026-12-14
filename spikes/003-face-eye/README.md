# Spike 003 – Mặt + mắt trên ESP32-S3 + OV3660

Firmware thử nghiệm riêng, **không đụng vào firmware chính**. Áp dụng những gì học được từ dự án
tham khảo [phuongproduc/Driver-Drowsiness-Detection-ESP32-S3-N16R8](https://github.com/phuongproduc/Driver-Drowsiness-Detection-ESP32-S3-N16R8-ESP-WHO-ESP-DL-v3-PFLD-)
(xem bản đánh giá trong project: `claude/ref-phuongproduc-ddd-review.md`).

Chỉ in số qua Serial. Không lưu ảnh, không WiFi (D-009, D-015).

## Học được gì và áp dụng ra sao

| Repo tham khảo | Áp dụng ở đây |
|---|---|
| OV3660 chạy cấu hình mặc định của driver + `brightness +1`, `saturation -2` | Pha 1 so sánh 4 cấu hình camera trên cùng model: preset 29,6 FPS hiện tại, mặc định, và hai bản có chỉnh sáng/màu. Nghi vấn: preset tốc độ cao giới hạn thời gian phơi sáng → ảnh tối → ít bắt được mặt. |
| ESPDet ngưỡng 0,3, chọn mặt lớn nhất (tài xế) | Dò lại mặt bằng MSR+MNP, nếu trượt thì ESPDet 0,3 → MNP; luôn chọn mặt lớn nhất. |
| Chạy PFLD cách quãng, chạy dày hơn khi EAR thấp | Bám mặt: đã có mặt thì chỉ chạy MNP (~6 ms) quanh khung cũ; mất mặt mới dò lại toàn khung. |
| EAR + PERCLOS + máy trạng thái có hysteresis | Không dùng PFLD (~519 ms/lần). Lấy tọa độ mắt từ MNP, đo 3 đặc trưng vùng mắt, **hiệu chuẩn theo từng người**, rồi đưa vào `eye_logic.c`: ngưỡng có vùng chết, bộ đếm nhắm X = 1,5 s, PERCLOS 60 s, NO_FACE. |
| Console `drowsy set` để chỉnh ngưỡng | Mọi ngưỡng nằm trong `firmware/main/spike_config.h` (D-005). |

Không học theo: phát video qua WiFi, AI chạy trên điện thoại, model PFLD (chậm, giấy phép chỉ dùng cho nghiên cứu).

## Chế độ canh camera

`SPIKE_APP_MODE_AIM 1` (hiện đang để `0`, chạy bài test đầy đủ) trong `firmware/main/spike_config.h`. LED ở GPIO3 (sáng ở mức 1, theo phép thử chân của feature 002):

| LED | Nghĩa |
|---|---|
| Sáng đứng | Thấy mặt, mặt nằm giữa khung hình và đủ gần (khoảng cách hai mắt ≥ 30 px) |
| Nháy nhanh | Thấy mặt nhưng lệch khỏi giữa khung hoặc ở quá xa |
| Tắt | Không thấy mặt |
| 3 chớp ngắn, nghỉ 2 s | Camera không khởi tạo được |

Mỗi giây chương trình dò lại toàn khung một lần, nên nếu bộ bám mặt "bám nhầm" khi không có ai thì LED sẽ tắt trong khoảng 1 giây.
Cửa sổ `run.bat` in dòng `SPIKE_AIM` mỗi giây kèm gợi ý (`FACE_AT_LEFT_OF_IMAGE`, `TOO_FAR`, `OK`...). Sau 5 phút cửa sổ ngừng ghi log nhưng board vẫn chạy, LED vẫn hoạt động.
Đổi về `0` để chạy bài test đầy đủ.

## Chạy

1. Cắm board vào cổng USB Serial/JTAG (COM4), đóng mọi Serial monitor khác.
2. Nhấp đúp `run.bat`. Lần đầu mất vài phút để tải component (cần internet).
3. Khi cửa sổ báo `RUN:`, ngồi trước camera và làm theo chữ/tiếng bíp trong cửa sổ
   (1 bíp = mở mắt, 2 bíp = nhắm mắt, 3 bíp = thông báo). Tổng khoảng 4 phút:
   - Pha 1 (~80 s): ngồi yên, mở mắt, nhìn camera. Board tự khởi động lại giữa các cấu hình camera (khởi tạo lại camera trong cùng một lần chạy làm board bị crash).
   - Pha 2 (~35 s): mở/nhắm mắt theo bíp để hiệu chuẩn.
   - Pha 3 (40 s): ngồi bình thường, nhắm/mở theo bíp; có 1 lần nhắm ngắn 1 s (không được báo động).
4. Log nằm ở `build/face-eye-spike/spike.log`. Tóm tắt: `python spikes/003-face-eye/analyze_log.py build/face-eye-spike/spike.log`.

Sau lần chạy đầu, cửa sổ chờ file `build/face-eye-spike/go.flag` để build + nạp + chạy lại (tạo file `done.flag` để thoát).

## Người đeo kính cận

Bài test đầy đủ đo cùng lúc hai bộ đặc trưng mắt để so sánh trên cùng dữ liệu:

- **raw** (`std`, `vgrad`, `dark`): ô mắt 0,50 × 0,34 lần khoảng cách hai mắt, lấy mọi điểm ảnh.
- **robust** (`std_r`, `vgrad_r`, `dark_r`): ô hẹp hơn (0,50 × 0,25) để gọng ít lọt vào; bỏ điểm ảnh lóa (độ sáng ≥ 240) và bỏ hàng tối chạy ≥ 80% bề ngang ô (vành gọng).
- Mắt có hơn 15% điểm lóa bị coi là "không đọc được": dùng mắt còn lại; cả hai không đọc được thì khung đó được xử lý như mất mặt ngắn (bộ đếm nhắm mắt giữ nguyên trạng thái).
- Thêm cấu hình camera `prod_ae-1` (giảm phơi sáng một nấc) để bớt đốm lóa cháy trắng.

Hiệu chuẩn tự chọn đặc trưng tách mở/nhắm tốt nhất trong 6 cái. `analyze_log.py` in độ tách (`sep`) của từng đặc trưng cho từng mắt, tỷ lệ lóa và số khung có vành gọng, để so lần chạy có kính và không kính.

## Test logic trên PC (D-008)

```
gcc -std=c99 -Wall -I firmware/main host_test/test_eye_logic.c firmware/main/eye_logic.c -lm -o t && ./t
```

## Ghi chú

- Thứ tự keypoint của esp-dl: mắt trái, khóe miệng trái, mũi, mắt phải, khóe miệng phải.
  Bench cũ tính `kp01_dist` là khoảng mắt trái → khóe miệng trái, không phải khoảng cách hai mắt.
- Đặc trưng mắt là heuristic, chưa có số liệu. Nếu không tách được mở/nhắm thì bước tiếp theo là
  train bộ phân loại mắt nhỏ trên Colab (dùng cùng tọa độ mắt từ MNP).
