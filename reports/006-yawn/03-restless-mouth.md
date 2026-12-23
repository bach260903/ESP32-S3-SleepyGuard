# 006-03: 55 cái ngáp đếm nhầm, và luật mới (D-032) (2026-12-23)

**Số liệu:** chuyến số 2 của máy ghi (`reports/010-trip-log/01-trip-recorder-check.md`): người dùng ngồi làm việc trước camera 21 phút,
không ai được dặn ngáp. Máy ghi mỗi giây một số: xác suất ngáp cao nhất trong giây đó. Không có hình nên không biết lúc đó người dùng
ăn, nói hay chống tay lên cằm.

| Phút | Khoảng cách hai mắt | Số đọc miệng (trung vị của mức cao nhất mỗi giây) | Số giây từ 0,60 trở lên | Ngáp bị đếm |
|---|---|---|---|---|
| 0–4 | 20–26 px | 0,03–0,25 | 0–39 % | 0 |
| 5–9 | 17–20 px | 0,42–0,80 | 33–78 % | 12 |
| 10–14 | 16–19 px | 0,57–0,73 | 43–65 % | 14 |
| 15–20 | 17–20 px | 0,54–0,73 | 33–77 % | 29 |

**Không phải do mặt nhỏ:** trên ảnh công khai bơm vào board, miệng không ngáp ở khoảng cách 17–23 px đọc đúng 300/300.

**Cái ngáp thật trông thế nào** (lượt có nhãn 2026-12-22 và lượt chụp 1, năm cái ngáp có nhãn): số đọc trung bình 0,88–0,97; miệng trước
đó há nhiều nhất 6 % thời gian. 55 cái nhầm: trước đó miệng há 15–100 % số giây trong 20 giây, và 42–95 % trong 60 giây.

**Luật mới:** trung bình trong lúc há từ 0,80; miệng há không quá 25 % thời gian trước đó (trung bình trôi, 30 giây).

| Thử trên PC, mã C của firmware | Luật cũ | Luật mới |
|---|---|---|
| Miệng cử động liên tục, 20 phút, 4 kiểu mức như trên board | 59–103 cái mỗi lượt | **0** |
| 1.600 lượt 15 phút, miệng há 30–79 % thời gian | – | **0** |
| 1.600 cái ngáp thật của người vừa lái vừa nói (há tới 18 % thời gian) | – | sót 6 |

Bài kiểm tra: `tests/host/test_yawn_detect.c`; mười cách cài lỗi vào mã đều bị bắt.

**Chưa biết:** luật mới với người thật trên board. Lần tới có người ngồi trước camera thì xem lại bằng máy ghi chuyến.
