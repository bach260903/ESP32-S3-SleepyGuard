# 010-01: Máy ghi chuyến trên board (2026-12-23 09:51 – 10:21, bản không kêu loa)

Ba lần chạy liên tiếp trên cùng board, không xoá flash giữa các lần: `t01` (128 giây), `t02` (1.230 giây, mỗi phút một lần nhắm mắt
giả 4 giây), `t03` (80 giây: đọc chuyến dài rồi xoá hết khi máy đang canh). Người dùng ngồi làm việc trước camera trong lúc chạy.

| Kiểm tra | Kết quả |
|---|---|
| Phân vùng `trips` mới, chưa có gì | `TRIP_READY result=ok start=1`, sẵn chỗ cho 11.219 giây (3 giờ) trước khi phải xoá thêm |
| Nạp lại, khởi động lại hai lần | các chuyến trước còn nguyên; chuyến mới là số 2, rồi 3 |
| Đọc lại chuyến dài (số 2) | 1.412 bản ghi trong 471 dòng, mất 1,3 giây; không thiếu dòng, không thiếu giây nào từ 1 tới 1.263, mọi byte kiểm tra đúng |
| Trang `xem_truc_tiep.html` với số liệu của board (qua cổng USB giả) | chuyến 1: 129 giây, 21 sự kiện, báo động ở 0:33 đúng như log, thiếu 0 dòng |
| Vòng lặp còi khi đang ghi (245 lần đo, mỗi lần 5 giây) | trễ nhiều nhất 21 ms, như khi không ghi |
| Báo động | 16/16 đúng 1,51–1,52 giây sau khi nhắm; còi tắt trong 1 ms khi mở mắt; `ALERT_CHECK PASS` |
| Tốc độ khung khi có mặt | 17–21 khung mỗi giây, như bản không ghi |
| Xoá hết khi máy đang canh (7 ô flash) | vòng lặp còi trễ nhiều nhất 28 ms; camera xuống 5 khung mỗi giây trong 5,5 giây; máy ghi tiếp ngay sau đó |
| Cảnh báo, lỗi trong log | chỉ có `CALIB_FAIL`: bản này tắt loa nên không ai nghe được bíp để làm theo |

Tám trong 19 lần nhắm mắt giả không thành báo động vì camera thấy người thật đang mở mắt trong 1,5 giây đó: đúng như thiết kế, camera
được tin hơn lệnh thử.

**Sửa sau lượt này**

- Xoá hết đọc lại cả 1.024 ô flash cho mỗi ô phải xoá (0,8 giây mỗi ô). Nay mỗi ô chỉ được xem một lần. Thử 20.000 lượt ghi, xoá và
  mất điện ngẫu nhiên trên PC: không sai, không mất bản ghi nào.
- `tools/check_alert_log.py` tính nhầm bíp hiệu chỉnh và bíp nhắc nghỉ là "còi không tắt khi mở mắt".

**Phát hiện nhờ máy ghi:** 55 cái ngáp đếm nhầm trong 21 phút, xem `reports/006-yawn/03-restless-mouth.md` (D-032).

**Ghi chú:** đọc danh sách mất khoảng 0,5 giây; trong lúc đó camera có thể mất một khung (`cam_hal: EV-EOF-OVF`). Chỉ xảy ra khi bấm xem
trên máy tính.

**Chưa thử:** trang nối thẳng với board (Chrome phải hỏi người dùng chọn cổng), và một chuyến đi thật trên xe (SC-004).
