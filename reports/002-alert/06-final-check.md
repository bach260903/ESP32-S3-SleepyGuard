# 06 – T016–T018: bài cuối 125 s và đối chiếu yêu cầu

Ngày: 2026-12-14. Bản thường: không probe, không fault injection (`06-final-125s-sdkconfig.txt`), có lệnh
thử. Log: `06-final-125s.log`, kịch bản `tools/scenarios/final_125s.txt`, chấm `06-final-autocheck.txt` (PASS).

## Bài 125 s (T016)
- Mắt mở suốt bài, trừ một lần nhắm cố ý ở giây 61. Lần nhắm này diễn ra **trong lúc PC ngừng đọc cổng
  serial 15 s** (giây 60–75), kèm 20 lệnh `EYE CLOSED` và 20 lệnh `HELLO` gửi dồn dập.
- 25 FRAME_REPORT (yêu cầu ≥ 24), invalid=0, 21,6–22,2 FPS. Mỗi cửa sổ 5 s đều 112 khung hợp lệ (cửa sổ
  đầu 108), kể cả trong lúc PC không đọc, nên hàng đợi camera không bị chặn.
- `ALERT_HEALTH` mỗi 5 s: khoảng trễ lớn nhất của vòng cảnh báo là 20 ms ở cả 25 lần báo (tick 20 ms),
  `dropped_logs=0`, `dropped_obs=0`. Vòng cảnh báo không bị log hay lệnh chặn.
- Báo động duy nhất là lần nhắm cố ý (ALARM ở 62,817 s, 1519 ms sau lệnh nhắm), không có báo động ngoài
  ý muốn. 43 lệnh đều có phản hồi (23 nhận, 20 từ chối).
- Không dùng microSD (FR-011).

## Đối chiếu FR/SC (T018)
| Yêu cầu | Bằng chứng | Kết quả |
| --- | --- | --- |
| FR-001 đầu vào thử, phản hồi lỗi rõ | `contracts/serial.md`, các log | Đạt |
| FR-002 năm trạng thái, log chuyển kèm lý do và mốc | `ALERT_STATE ... reason= at_ms= source=` | Đạt |
| FR-003 / SC-001 0,75 s và 1,5 s, cấu hình một nơi | 750–759 ms, 1509–1519 ms; `bringup_config.h` | Đạt |
| FR-004 hai mẫu còi khác nhau | NGHI NGỜ 100/1000 ms, BÁO ĐỘNG 200/200 ms | Đạt |
| FR-005 / SC-002 tắt khi mở hoặc ACK, không kêu lại cùng đợt | tắt sau 0 ms; 0 lần kêu sau ACK | Đạt |
| FR-006 / SC-003 mẫu lỗi riêng, lặp 5 s, ACK chỉ im còi | 0 ms; 5009/5000/5000 ms; LED và log vẫn lặp | Đạt |
| FR-007 lỗi được ưu tiên, bỏ mốc nhắm cũ, báo từ lúc chốt | lỗi thật: báo ở mốc chốt; mở/nhắm không xóa lỗi | Đạt |
| FR-008 / SC-004 năm mẫu LED khác nhau | test PC; quan sát người dùng | Đạt |
| FR-009 chân và mạch kiểm bằng phép thử và quan sát | `01-pin-probe-check.md` | Đạt (loa qua 200 Ω theo D-013) |
| FR-010 logic thử trên PC; output có bằng chứng board | test PC; các log board | Đạt |
| FR-011 log và lệnh không chặn vòng cảnh báo | bài 125 s có 15 s PC không đọc và lệnh dồn dập | Đạt |
| FR-012 không lưu hay truyền ảnh | chỉ log văn bản | Đạt |
| SC-005 lỗi camera thật và toàn bộ chuỗi giả lập | `04-us2-real-fault.log`, `05-us2-us3.log` | Đạt |
| SC-006 125 s mắt mở không lỗi khung, không báo nhầm | `06-final-125s.log` | Đạt |

## Còn lại
- Quan sát LED và loa của người dùng cho US1–US3: đã xác nhận 2026-12-14 20:22.
- Bổ sung sau bài cuối: còi báo động kêu tối đa 1 phút mỗi đợt nhắm (D-006), đo trên board đúng 60 000 ms
  (`07-alarm-max-1min.log`, `07-alarm-max-1min-autocheck.txt`).
- Nút ACK vật lý: chưa có chân được kiểm chứng; hiện dùng lệnh `ALERT ACK`.
- Commit Git: làm ngày 2026-12-14 theo yêu cầu người dùng, trên nhánh `feature/002-alert-d017`.
