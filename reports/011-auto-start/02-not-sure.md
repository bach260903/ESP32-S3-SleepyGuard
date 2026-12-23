# 011-02: Vì sao buổi tối đầu tiên báo nhầm 12 lần, và luật "chưa chắc" (2026-12-24)

## 1. Chuyện gì đã xảy ra

Máy ghi chuyến, lần bật 17, bản D-034, người dùng đeo kính ngồi làm việc, 23/12 từ 23:21 (p = số đọc "nhắm" trung bình mỗi giây, d = khoảng cách
hai mắt trong ảnh):

| Phút | d | p giữa | p cao (95 %) | |
|---|---|---|---|---|
| 0–3 | 31–34 px | 0,13–0,19 | 0,41–0,50 | ngồi gần: yên |
| 4–7 | 32 → 23 px | 0,42–0,58 | 0,68–0,77 | bắt đầu ngả lưng ra sau |
| 8–14 | 23–26 px | 0,42–0,61 | 0,63–0,76 | |
| 15–17 | 26–31 px | 0,38–0,42 | 0,59–0,61 | |

12 lần báo động đều nằm sau phút thứ 4: 9 lần khi ngồi xa (phần lớn 17–29 px), 3 lần khi ngồi gần nhưng mặt hạ thấp. Số đọc lúc báo 0,57–0,84, kéo dài
1,6–8,3 giây.

Ghi tiếp từng khung (`tools/live_log.py`, 15 phút, 23:40–23:55, 6.709 dòng) cho thấy bản chất của số đọc lưng chừng:

| Khoảng cách hai mắt | p giữa | p cao (90 %) | Hai mắt lệch nhau |
|---|---|---|---|
| từ 36 px | 0,04 | 0,29 | 0,08 |
| 32–36 px | 0,09 | 0,41 | 0,12 |
| 28–32 px | 0,39 | 0,64 | 0,34 |
| 24–28 px | 0,45 | 0,68 | 0,41 |
| dưới 24 px | 0,51 | 0,71 | 0,34 |

32 px là cách camera khoảng 50 cm, 28 px khoảng 56 cm (ước theo ống kính 65°, chưa đo). Ở xa, mắt sau kính chỉ còn vài chục điểm ảnh: từng mắt nhảy từ
0,2 tới 0,95 giữa hai khung liền nhau, và thường một mắt đọc "nhắm" còn mắt kia đọc "mở".

## 2. Cái gì tách được mắt mở kiểu này với mắt nhắm thật

Trung bình của 1,5 giây liền nhau, không phải từng khung:

| Trung bình 1,5 giây | Mắt mở (15 phút trên) | Mắt nhắm thật (19 lần có nhãn, đeo kính) |
|---|---|---|
| từ 0,60 | 32 giây | 16/19 |
| từ 0,70 | 4,4 giây | 13/19 |
| **từ 0,80** | **0 giây** | **12/19** (cả 5 lần nhìn thẳng: 0,89–0,99) |

Bảy lần còn lại là lúc quay đầu, cúi hoặc ngửa. Đã thử thêm: lấy mắt đọc thấp hơn trong hai mắt. Gần như không hơn gì trung bình.

## 3. Luật mới (D-035)

Trung bình từ mức "ngưỡng + 60 % quãng đường tới mắt nhắm" thì tính ngay như trước (bíp 0,75 giây, báo động 1,5 giây). Thấp hơn thì chờ 2,5 giây
rồi mới tính, nên báo động ở 4 giây.

Chạy lại bằng mã C của firmware. Hai buổi ngồi thật chỉ có một số mỗi giây, nên thêm dao động từng khung đúng như đã đo:

| | Lần 16, 25 phút | Lần 17, 17 phút | 20 phút làm việc | Ba lượt có nhãn: bắt được / báo nhầm |
|---|---|---|---|---|
| D-034: báo động / bíp nhắc / lời khuyên | 11 / 45 / 13 | 6 / 18 / 8 | 3 / 14 / 9 | 7/20 / 1 trong 46 bước |
| **D-035** | **1 / 2 / 3** | **1 / 1 / 0** | 2 / 3 / 3 | 6/20 / **0 trong 46** |

Lần nhắm bị mất: quay đầu sang phải, số đọc 0,75, chỉ dài 2,9 giây. Một lần khác đến chậm hơn 2 giây (kính loá, số đọc tụt xuống 0,64 gần một giây
giữa chừng). Mọi lần còn lại báo đúng lúc như trước.

**Lái giả lập** (`tests/host/sim_drives.c`, 5 × 200 giờ):

| Mắt nhắm đọc từ | Mắt mở đọc tới | Lần ngủ | Bị sót | Báo sau: trung bình / lâu nhất (D-034) | Báo nhầm khi mắt mở (D-034) |
|---|---|---|---|---|---|
| 0,88 | 0,45 | 2.519 | 0 | 1,6 / 6,6 giây (1,6 / 6,6) | 0 (0) |
| 0,80 | 0,45 | 2.529 | 0 | 1,9 / 6,6 giây (1,7 / 6,6) | 0 (0) |
| 0,70 | 0,45 | 2.575 | 1 (1) | 2,9 / 6,8 giây (1,6 / 6,7) | 0 (0) |
| 0,88 | 0,60 | 2.530 | 0 | 1,7 / 6,6 giây (1,6 / 6,6) | 43 (224) |
| 0,80 | 0,60 | 2.550 | 0 | 2,1 / 6,7 giây (1,7 / 6,6) | 27 (212) |

**Không bao giờ chặn hẳn:** 600.000 giấc ngủ ngẫu nhiên (mắt không mở lần nào; tư thế, độ chắc, mất mặt dưới 2 giây đổi lung tung) đều được báo
trong 6,5 giây cộng tối đa hai khung hình. 40.000 giấc trong số đó nằm trong `test_eye_decision.c`.

**Đã thử và bỏ:** ngưỡng 65 % thay cho 60 % (ít báo nhầm hơn chút nữa, nhưng sót 10/2.575 giấc ngủ có số đọc thấp thay vì 1); cho "chắc" tụt thêm 0,05
mới quay lại chờ (báo nhầm và lời khuyên tăng lại gấp đôi); chờ 2,0 hoặc 3,5 giây (gần như không khác).

## 4. Trên board, có người ngồi thật

Bản đầu của luật này, 23:57–00:12, 15 phút, cùng người, cùng đèn: **2 lần báo động**, 6 lần bíp nhắc. Cùng những số đọc đó đưa qua D-034 thì là 9 lần
báo động, qua bản cuối là 3 (tính trên 10 số mỗi giây, nên bỏ sót vài khung mắt mở mà board có thấy).

1. Kêu 0,6 giây lúc nhìn xuống thấp. **Lỗi của luật mới:** tư thế nhảy về "bình thường" một khung giữa lúc đang cúi, và máy tính lần chờ là đã đủ.
   Đã sửa: đang cúi thì vẫn chờ đủ 5 giây như D-020; thêm test.
2. Kêu 1,1 giây sau khi cả hai mắt đọc 0,80–0,98 suốt 7,7 giây, mặt hạ thấp gần nửa khoảng cách hai mắt: mí mắt hạ hẳn để nhìn thứ ở thấp. Camera
   thấy giống hệt nhắm mắt; máy báo sau 6,5 giây đúng như thiết kế.

Bản đã sửa (`n11`, 00:13): dựng 0 cảnh báo, chạy, `PRODUCTION_BINARY PASS`; lúc đó ghế đã trống nên **chưa có số đo với người ngồi**.

## 5. Test

15 file test PC xanh, có ASan/UBSan. Cài 51 lỗi vào mã mới, mỗi lần một lỗi: test bắt được 48. Ba lỗi còn lại không đổi hành vi (mức "chắc" được đặt lại
ở mỗi khung hình).

## 6. Còn lại

- Đọc máy ghi chuyến sau một buổi ngồi bình thường với bản này (SC-004), và thử nhắm mắt 2 giây (SC-005).
- Camera ở bàn đang nhìn thấp: mắt nằm sát mép trên ảnh (hàng 20–30 trong 240). Ngẩng camera lên và để cách mặt 40–50 cm thì mắt mở đọc rõ hơn nhiều so
  với mọi luật nào ở trên.
- Trong xe, người lái nhìn xa nên mí mắt mở hơn lúc nhìn màn hình thấp; ngược lại camera trên táp-lô thường cách mặt 60–80 cm, đúng vùng đọc kém khi
  đeo kính. Chưa đo.
