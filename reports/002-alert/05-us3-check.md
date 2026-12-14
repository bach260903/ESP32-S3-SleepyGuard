# 05 – T013–T015: US3 không thấy mặt, đầu vào thử, năm mẫu LED (board)

Ngày: 2026-12-14. Log: `05-us2-us3.log`, chấm tự động `05-us2-us3-autocheck.txt` (PASS).

- Test PC: đỏ `05-us3-red.txt` (us3_no_face rớt 7 assertion), xanh `05-us3-green.txt` (tất cả nhóm PASS, cả
  khi bật `-fsanitize=address,undefined`).
- `FACE LOST`: `AWAKE → NO_FACE reason=face_lost`; im lặng, LED nháy chậm; bộ đếm nhắm bị xóa.
- `EYE CLOSED` sau NO_FACE: `NO_FACE → AWAKE reason=closed_after_no_face`, rồi NGHI NGỜ sau 751 ms và BÁO
  ĐỘNG sau 1511 ms tính từ chính lệnh này.
- Lệnh sai `HELLO`: `MOCK_INPUT result=rejected reason=unknown_command`, không đổi trạng thái, không kêu.
- Bảng mẫu (logic `alert_pattern`, kiểm trên PC: năm mẫu LED khác nhau từng đôi trong 5 s):

| Trạng thái | Loa | LED |
| --- | --- | --- |
| TỈNH | im | sáng liên tục |
| NGHI NGỜ | 100 ms mỗi 1 s | 100 ms mỗi 1 s |
| BÁO ĐỘNG | 200 ms bật / 200 ms tắt | 200 ms bật / 200 ms tắt |
| LỖI CAMERA | 3 xung 100 ms, lặp mỗi 5 s (im sau ACK) | 3 xung, lặp mỗi 5 s (cả sau ACK) |
| KHÔNG THẤY MẶT | im | 200 ms mỗi 2 s |

- Quan sát (SC-004): người dùng xác nhận 2026-12-14 20:22: LED và loa đúng như bảng kịch bản; phân biệt được các trạng thái.
