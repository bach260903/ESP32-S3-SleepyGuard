# 009-01: Số liệu trực tiếp trên board (2026-12-23 01:53, bản không kêu loa, không có người)

Kịch bản `tools/scenarios/live_check.txt`, log `01-live-check.log`, 110 giây.

| Kiểm tra | Kết quả |
|---|---|
| Có dòng `LIVE` khi được hỏi | 416 dòng, mỗi khung hình một dòng (180 ms khi không thấy mặt) |
| `LIVE OFF` | dừng ở 19,7 giây, đúng lúc |
| Không hỏi lại | tự dừng ở 89,7 giây, tức 60 giây sau lần hỏi cuối |
| Tốc độ khung | 5,56 mỗi giây cả khi gửi và khi không gửi (không có mặt thì máy tìm trên cả ảnh) |
| Vòng lặp còi | trễ nhiều nhất 21 ms, như khi không gửi |
| Báo động trong lúc gửi | 2/2 đúng 1,5 giây, `ALERT_CHECK PASS`, 0 cảnh báo |
| Trang đọc lại log này qua cổng USB giả, dòng bị cắt vụn | hiện đúng: không thấy mặt, chờ thấy rõ mặt, 2 lần báo động, và cảnh báo "bản thử ban đêm: loa bị tắt" |

**Chưa thử:** trang nối thẳng với board (Chrome phải hỏi người dùng chọn cổng), và số liệu khi có người ngồi trước camera.
