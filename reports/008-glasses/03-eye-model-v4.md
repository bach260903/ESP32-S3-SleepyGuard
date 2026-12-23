# 008-03: Mô hình mắt v4 cho người đeo kính (2026-12-22 23:23 – 2026-12-23 02:29)

**Học từ:** ảnh công khai (MRL Eye, closed-open-eyes) có vẽ thêm gọng kính, loá, đầu quay; rồi hai lượt chụp có nhãn của người dùng
trên chính board này (đeo kính, buổi tối, đèn sáng): 502 + 944 ô mắt. Các ô mắt chỉ nằm trên máy người dùng (D-024).
**Cách chấm:** học với lượt này, thử trên lượt kia. Bỏ phần đầu mỗi bước vì người thử còn đang đọc màn hình.

## 1. Trên lượt chụp mà mô hình chưa thấy

Mắt mở bị đọc là nhắm / mắt nhắm bị đọc là mở, tính theo khung hình (nhiều tư thế: quay, cúi, ngửa, nói, cười):

| | Lượt 1 (126 khung) | Lượt 3 (227 khung) |
|---|---|---|
| v2, ngưỡng cũ (trung điểm) | 42 % / 14 % | 47 % / 23 % |
| **v4¹, ngưỡng mới** (mắt mở + 0,30) | **21 % / 13 %** | **37 % / 20 %** |
| v2 khi bỏ các khung quay đầu² | 38 % / 25 % | 40 % / 19 % |
| **v4¹ khi bỏ các khung quay đầu²** | **15 % / 8 %** | **24 % / 17 %** |

¹ Trung bình 3 lần học với cùng công thức, bỏ lượt đang thử ra. ² Quay quá 0,25: D-030 giữ lại các khung này.

Giữ ngưỡng cũ thì v4 bỏ sót 33–35 % khung mắt nhắm (một lần học), vì vậy D-027 đổi cả luật ngưỡng.

Cả chuỗi quyết định (mã C của firmware, chạy lại trên PC với số của lượt chưa thấy):

| | Báo nhầm khi mắt mở | Bắt được khi nhắm³ |
|---|---|---|
| v2, luật cũ | 5/26 bước, tổng 7,8 giây | 7/15 |
| **v4¹, luật mới (D-027, D-028, D-030)** | **2/26 bước, 4,1 giây** | 7/15 |

³ Mỗi bước nhắm chỉ dài 4 giây; bước nào người thử đang rời tư thế lái thì được giữ lại tối đa 5 giây nên không kịp kêu.

**Đã thử thêm trong đêm** (mỗi cách học 3 lần, thử trên lượt chưa thấy; điểm là trung bình độ đúng và AUC khi nhìn thẳng): cách đang
dùng 0,878; bỏ các ô quay đầu khi học 0,862; thêm luật học theo cặp hai mắt 0,875. Trung bình trọng số của 3 lần học và đọc thêm ảnh
soi gương đều không hơn. Khác biệt nằm trong sai số nên giữ v4 đã thử trên board.

## 2. Trên board, 2.048 ảnh công khai (`03-inject-v4.log`)

Tự kiểm tra mô hình lệch 0,000; 5,3 ms mỗi mắt như v2; 0 cảnh báo; thấy mặt như v2.

| | Mắt mở đọc đúng | Mắt nhắm đọc đúng |
|---|---|---|
| Không kính: v2 ở 0,45 / v4 ở 0,32 | 100 % / 99,0 % (685 ảnh) | 99,9 % / 100 % (703) |
| Có kính: v2 ở 0,45 / v4 ở 0,32 | 97,5 % / 97,5 % (244) | 99,1 % / 99,1 % (116) |

Hai ngưỡng là mức mà hiệu chỉnh cho ra với từng mô hình. Kém v2 nhiều nhất 1 điểm: FR-001 đạt.

## 3. Giới hạn

- Hai lượt chụp, một người, một cặp kính, một buổi tối. Người khác hoặc ban ngày: chưa đo.
- Trên ảnh **hồng ngoại** của 4 người lạ (MRL), sai trung bình tăng từ 4,2 % lên 7,7 %. Camera này không chụp hồng ngoại; dùng camera
  hồng ngoại thì phải học lại.
- Liếc mắt xuống mà không cúi đầu vẫn đọc là nhắm (0,97), như v2.
- Quay đầu nhiều: mọi mô hình đều đoán gần như ngẫu nhiên. Vì vậy có D-030.
