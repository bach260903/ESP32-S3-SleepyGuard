# 008-04: Lượt đo ban ngày, đeo kính (2026-12-23 11:36)

Người dùng đeo kính, ngồi trước camera ban ngày, làm theo tiếng bíp 153 giây (`tools/do_mat_kinh.bat`). Mỗi khung hình được cả hai mô
hình mắt đọc; mỗi bước nửa thời gian nhìn toàn khung, nửa thời gian phóng to 1,6 lần. Log chỉ có số:
`04-day-run.log`. Hiệu chỉnh đạt ngay lần đầu: mắt mở 0,02, mắt nhắm 0,90.

**Người ta không nhắm mắt đúng lúc bíp:** có bước nhắm sau 0,7 giây, có bước 3,6 giây, bước đầu tiên gần như không nhắm. Vì vậy lúc nhắm và
mở thật được lấy theo thời điểm **cả hai** mô hình cùng đổi trạng thái, không lấy theo nhãn của bước. Các báo cáo trước lấy theo nhãn nên
đánh giá thấp cả hai mô hình.

## 1. Mô hình nào đọc đúng hơn

Mắt mở đọc nhầm thành nhắm / mắt nhắm đọc nhầm thành mở, tính theo khung, ngưỡng là trung điểm của riêng từng mô hình:

| | v2 | v4 | **Trung bình hai mô hình** |
|---|---|---|---|
| Ngày, nhìn thẳng và cúi | 0,8 / 2,3 % | 0,4 / 4,7 % | **0,8 / 2,3 %** |
| Ngày, quay đầu | 7 / 14 % | 39 / 29 % | **13 / 18 %** |
| Tối¹ lượt 1, nhìn thẳng | 35 / 50² % | 8 / 25² % | **12 / 42² %** |
| Tối¹ lượt 3, nhìn thẳng | 26 / 6 % | 11 / 12 % | **17 / 12 %** |
| Ảnh công khai có kính qua board | 2,5 / 0,9 % | 2,0 / 6,9 % | **2,5 / 0,9 %** |

¹ Hai lượt chụp 2026-12-22; v4 ở đây là mô hình cùng công thức, chưa thấy lượt đang thử. ² Chỉ 12 khung mắt nhắm. Tối, quay đầu: cả ba đều
gần như đoán mò.

v4 học từ hai lượt buổi tối nên tốt vào buổi tối và kém đi ở ban ngày khi quay đầu. Không mô hình nào tốt ở mọi nơi; trung bình thì không
nơi nào tệ.

## 2. Ngưỡng

Cả chuỗi quyết định (mã C của firmware, chạy lại trên PC với số của log):

| | Ngày: báo nhầm | Tối: bước mắt mở bị báo | Tối: bước nhắm bắt được |
|---|---|---|---|
| v4, ngưỡng "mắt mở + 0,30" (bản đêm qua) | 9,2 giây | 2/26, 4,1 giây | 7/15 |
| v2, trung điểm | 0,1 giây | 4/26, 7,1 giây | 6/15 |
| v4, trung điểm | 0 giây | 0/26 | 4/15 |
| **Trung bình, trung điểm (D-033)** | 4,2 giây³ | **0/26** | 4/15 |

³ Một lần: mắt nhắm thật khi đầu quay mạnh sang phải (báo động đúng), rồi mở mắt mà đầu vẫn quay nên máy chưa thấy mắt mở, còi kêu thêm 4
giây. Ngày: cả bốn cách đều bắt được 3/5 lần nhắm dài hơn 2 giây; hai lần còn lại bị giữ vì đầu vừa dịch 6 cm khỏi chỗ hiệu chỉnh và chưa đủ 30
giây để máy nhớ chỗ mới (D-020, D-028). Tối: mỗi bước chỉ dài 5 giây và người thử nhắm muộn 1–3 giây, nên số bắt được thấp; khi nhìn thẳng và đã
nhắm thật thì cả hai mô hình thường đọc trên 0,9 (lượt 1 có lúc xuống 0,5–0,7).

## 3. Phóng to khuôn mặt (SC-004)

| Quay đầu | Toàn khung | Phóng to |
|---|---|---|
| Trung bình hai mô hình | 13 / 18 % | 21 / 7 % |
| v2 | 7 / 14 % | 20 / 2 % |
| v4 | 39 / 29 % | 35 / 22 % |
| Thấy mặt khi quay phải | 110/145 khung | 85/110 khung |

Sai trung bình gần như nhau, nhìn thẳng thì không khác. **Không đủ lý do để bật**; vẫn nhìn toàn khung như người dùng muốn.

## 4. Lỗi tìm thấy

Quay đầu mạnh sang phải thì hai mắt trong ảnh chỉ còn cách nhau một nửa, và 63 khung bị coi là **mặt người khác**: không đọc mắt, sau 2 giây coi
như ghế trống. Ngủ ở tư thế đó thì hơn 20 giây mới kêu. Nay so cả khoảng cách từ mắt xuống mũi (không đổi khi quay đầu), nên vẫn là người lái
và kêu sau tối đa 6,5 giây. Test: `test_posture_gate.c`, `test_detect_service.c`, đỏ với luật cũ.

Mô hình ngáp trong lượt này: 2.436 khung, chỉ 4 khung vượt 0,5, dài nhất 50 ms: không cái ngáp nhầm nào.

## 5. Trên board

**2.048 ảnh công khai qua firmware mới** (`04-inject-both.log`, 12:00–12:13, không cần ai): số board đọc ra đúng bằng trung bình của hai lượt
chạy riêng v2 và v4 đêm trước, lệch nhiều nhất 0,0005 trên 3.928 mắt; thấy mặt như cũ; 0 cảnh báo. Ngưỡng 0,46 và 0,50 cho cùng kết quả:

| | Mắt mở đọc đúng | Mắt nhắm đọc đúng |
|---|---|---|
| Không kính | 685/685 (100 %) | 701/703 (99,7 %) |
| Có kính | 238/244 (97,5 %) | 115/116 (99,1 %) |

Mô hình thứ hai tốn thêm 10 ms: 27,4 → 37,5 ms mỗi ảnh khi đang bám mặt. Trong lượt đo với người, bản đo cũng đã chạy cả hai mô hình trên
mọi khung: trung bình 15 khung mỗi giây khi thấy mặt. Bản thường cũng vậy: 14–15 theo máy ghi chuyến (trước là 18–21).

**Bản thường** (`n09`, 12:14): tám mẫu kiểm tra mắt và bốn mẫu ngáp đều lệch 0,000; nạp mô hình 0,59 giây; RAM trong còn 125 KB (trước 128 KB);
0 cảnh báo; `PRODUCTION_BINARY PASS`.

**Với người ngồi thật:** máy ghi chuyến trưa và chiều cùng ngày cho thấy lúc bật máy hiệu chỉnh luôn hỏng khi không ai làm theo bíp. Vì vậy có
D-034 (`reports/011-auto-start/01-why-and-check.md`).
