# 011-01: Vì sao bỏ hiệu chỉnh lúc bật máy, và kiểm tra cách mới (2026-12-23)

## 1. Máy ghi chuyến nói gì về ngày 23/12

`tools/doc_chuyen_di.bat` đọc 14 lần bật máy, 5 lần có người ngồi ngoài các lượt đo. Người dùng ngồi làm việc, không để ý tiếng bíp:

| Lần | Firmware | Thấy mặt | Hiệu chỉnh | Ngưỡng dự phòng | Hậu quả |
|---|---|---|---|---|---|
| 3 | v4 | 2:21 | hỏng 3/3 | 0,80 | |
| 13 | v4 | 6:03 | hỏng 3/3 | 0,80 | 9 lần báo với số đọc 0,86–0,97, cách nhau vài giây: có vẻ là nhắm mắt thử máy |
| 14 | v4 | 3:13 | hỏng 3/3 | **0,29** | 8 lần báo trong 2:42, kêu tổng 46 giây, số đọc phần lớn 0,45–0,90 |
| 15 | D-033 | 3:02 | hỏng 3/3 | 0,54 | 3 lần báo: hai lần nhìn xuống thấp 8 và 25 giây, một lần rời khung hình |
| 16 | D-033 | 2:27 | hỏng 3/3 | 0,80 | tư thế gốc lấy lúc đang ngồi xuống: **bị coi là người lạ** 65 trong 105 giây |

Máy chạy liền 10 giờ 43 phút, không khởi động lại, không mất bản ghi nào.

## 2. Ngưỡng nên nằm ở đâu

Số đọc trung bình của hai mô hình ở lúc mắt mở thật và nhắm thật (mở đọc nhầm / nhắm dưới ngưỡng, %):

| Ngưỡng | Ngày, thẳng | Tối 1, thẳng¹ | Tối 3, thẳng | Ngày, quay đầu | Tối 3, quay đầu |
|---|---|---|---|---|---|
| 0,46 (gần điểm giữa) | 1,2 / 0 | 9,6 / 29 | 19,3 / 9 | 25 / 3 | 72 / 29 |
| 0,55 | 1,0 / 0 | 8,3 / 29 | 13,5 / 9 | 15 / 10 | 49 / 37 |
| **0,60** | 1,0 / 0 | 6,4 / 29 | 10,6 / 11 | 8 / 15 | 41 / 49 |
| 0,65 | 1,0 / 0 | 3,8 / 38 | 8,7 / 12 | 3 / 28 | 26 / 60 |
| 0,70 | 1,0 / 1 | 1,3 / 42 | 7,2 / 14 | 2 / 41 | 26 / 74 |

¹ Chỉ 24 khung mắt nhắm. Từ điểm giữa lên 0,60: khi nhìn thẳng gần như không mất mắt nhắm nào mà mắt mở đọc nhầm giảm một nửa.

## 3. Cả chuỗi quyết định, chạy lại bằng mã C của firmware

Ba lượt có nhãn, hai mô hình cùng đọc: hai buổi tối 22/12 và ban ngày 23/12:

| | Nhắm bắt được | Bước mắt mở bị báo | Thời gian báo nhầm |
|---|---|---|---|
| D-033, hiệu chỉnh đúng, điểm giữa | 7/20 | 1/46 | 4,2 giây |
| **D-034, không hiệu chỉnh gì** | **7/20** | 1/46 | **dưới 0,1 giây** |

Các bước chỉ dài 4–5 giây và nhiều bước quay đầu, nên số bắt được thấp ở cả hai. Mọi lần nhắm hẳn (số đọc trên 0,85) từ 1,7 giây trở lên ở
tư thế lái đều bị báo sau 1,5–1,7 giây; những lần sót là lúc quay đầu, cúi, hoặc vừa đổi chỗ ngồi (được giữ lại tối đa 5 giây, D-020).

Sáu chuyến đã ghi (mỗi giây một số), số lần báo và tổng thời gian kêu:

| | 20 phút làm việc | Lần 3 | Lần 14 | Lần 15 | Lần 16 |
|---|---|---|---|---|---|
| Ngưỡng cố định 0,46 | 17, 296 giây | 4, 89 | 6, 63 | 6, 36 | 11, 58 |
| Ngưỡng cố định 0,60 | 18, 80 giây | 4, 25 | 5, 39 | 3, 22 | 7, 30 |
| **D-034** | **5, 41 giây** | **0** | 5, 39 | 3, 22 | **1, 1** |

Những lần còn lại có số đọc trên 0,80 nhiều giây liền: nhìn xuống thấp hoặc nhắm mắt thật; máy không phân biệt được hai việc này (D-020).

**Cái giá:** bảy lượt cũ (15–22/12) chỉ có số của mô hình v2, khi đó mắt nhắm sau kính buổi tối chỉ đọc 0,42. Với chúng, D-034 bắt 6/26 thay vì
23/26. Nếu hai mô hình gặp lại điều kiện như vậy thì phải hiệu chỉnh bằng nút BOOT. Vì vậy README có bước thử nhắm mắt 2 giây khi xe còn đỗ.

## 4. Test

`test_eye_auto.c` (mới), `test_eye_calib.c`, `test_eye_decision.c`, `test_posture_gate.c`, `test_detect_service.c` (thêm `test_start`): xanh, có
ASan/UBSan. Cố tình cài 40 lỗi vào mã mới, mỗi lần một lỗi: test bắt được cả 40 (lần đầu sót 5, đã thêm test).

**Lái giả lập 2.500 giờ** (`tests/host/sim_drives.c`: mã thật của firmware, người lái ngẫu nhiên: ngồi xuống, chớp mắt, đổi chỗ, nhìn gương, nhìn
điện thoại, ánh sáng đổi, ngủ 7,5–14 giây, có lúc gục đầu):

| Mắt nhắm đọc từ | Mắt mở đọc tới | Lần ngủ | Bị sót | Báo sau (trung bình / lâu nhất) | Báo nhầm khi mắt mở |
|---|---|---|---|---|---|
| 0,88 | 0,45 | 6.338 | 0 | 1,7 / 6,6 giây | 0 |
| 0,80 | 0,45 | 6.467 | 0 | 1,7 / 6,6 giây | 0 |
| 0,88 | 0,60 | 6.411 | 0 | 1,7 / 6,6 giây | 486 (khoảng 1 lần mỗi giờ, ngay sau khi ánh sáng đổi) |
| 0,70 | 0,30 | 6.337 | 0 | 1,7 / 6,6 giây | 0 |
| 0,60 | 0,20 | 6.401 | 1 | 1,7 / 8,5 giây | 0 |

## 5. Trên board

`n10` (23:21), bản thường, người dùng đang ngồi làm việc buổi tối, không làm gì thêm: bắt đầu canh **4,3 giây** sau khi có điện (mắt mở 0,03,
ngưỡng 0,56), sau đó ngưỡng đi theo 0,56 → 0,64 → 0,62, 45 giây không báo nhầm. 0 cảnh báo, RAM trong còn 125 KB, `PRODUCTION_BINARY PASS`.

**Nhưng 18 phút sau đó thì không đạt.** Cùng bản đó, cùng buổi tối (23:21–23:39, người dùng cứ ngồi làm việc): máy canh 16,5 phút, báo động nhầm
**12 lần** (44 lần mỗi giờ; SC-004 cho phép dưới 3), thêm 25 lần bíp nhắc và 8 lời khuyên nghỉ. Nguyên nhân và cách sửa ở `02-not-sure.md`.
