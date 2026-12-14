# Feature 002 bench validation

This feature is a bench prototype. It does not detect eyes from camera images and has not been validated for driving.

## Prerequisites

- ESP32-S3 CAM N16R8 with OV3660, USB power, ESP-IDF v5.5.2 and esp32-camera 2.1.9.
- Còi và LED đã được nối theo sơ đồ thực tế. Trước khi bật bất kỳ chân còi nào, xác nhận mạch có tầng đệm hoặc điện trở hạn dòng và hoạt động ở 3,3 V. Không bao giờ nối loa hai dây trực tiếp vào GPIO mà thiếu điện trở.
- **Phần cứng đã xác nhận (2026-12-14, `reports/002-alert/01-pin-probe-check.md`):** LED ở GPIO3 nối tiếp 200 Ω, mức 1 là sáng. Loa hai dây ở GPIO2 nối tiếp 200 Ω, không transistor, phát âm 2 kHz qua LEDC timer 1 / kênh 1. Cách nối này chỉ dùng trên bàn thử (D-013): tiếng nhỏ; bản trong xe cần mạch đệm cho còi lớn.
- Xác định cổng COM hiện tại; COM4/COM5 chỉ là các lần đo trước.

## 1. Chốt chân bằng phép thử đầu tiên

1. Build/nạp chế độ pin probe hữu hạn theo T001. Mỗi lần chỉ cấp một chân ứng viên; giữ các chân khác ở trạng thái an toàn. Không thử các chân camera, flash, PSRAM và USB.
2. Thu `reports/002-alert/01-pin-probe.log` với `tools/capture_serial.py`.
3. Quan sát bằng mắt và tai khi từng chân bật/tắt. Điền vào `01-pin-probe-check.md`: ứng viên, mức điện, loại mạch, LED sáng/tắt, còi kêu/im, cực tính, thời điểm quan sát và kết luận.
4. Chỉ sau khi log **và** quan sát khớp, chốt bảng chân và chạy lại khởi động camera. Nếu còi thụ động có đệm, thử âm tần ngắn; nếu module active có đệm, thử nhịp bật/tắt. Không suy từ ảnh hoặc nhãn chân.

## 2. Logic PC

Chạy `tests/host/run_tests.ps1`. Kiểm tra mốc 749/750/1499/1500 ms, mắt mở, ACK, không thấy mặt, lỗi camera, phục hồi và thời gian nhảy lùi. Test PC phải rớt tại assertion mới trước khi thêm logic và xanh sau triển khai.

## 3. Board theo từng checkpoint

Build và flash từng phase. Dùng `python tools/capture_serial.py --port COMx --seconds 125 --output reports/002-alert/local.log` hoặc `--usb-jtag` nếu console đang ở USB Serial/JTAG. Đọc `contracts/serial.md` để phát lệnh và đối chiếu output.

| Ca | Lệnh / kích thích | Quan sát |
| --- | --- | --- |
| Hai mức | `EYE OPEN`, `EYE CLOSED` | NGHI NGỜ tại 0,75 s, BÁO ĐỘNG tại 1,5 s; âm và LED khác nhau |
| Tắt | `ALERT ACK` hoặc nút đã chứng minh, rồi `EYE OPEN` | còi tắt ≤100 ms, không tự bật lại trong cùng đợt |
| Không thấy mặt | `FACE LOST` | trạng thái/LED riêng, còi ngủ gật tắt |
| Lỗi camera | `CAMERA FAULT`; thêm ca lỗi thật | mẫu lỗi ba bíp, log mỗi 5 s; sau `CAMERA RECOVERED` và khung hợp lệ thì về TỈNH |
| Bản thường | `EYE OPEN`, chạy 125 s | camera tiếp tục báo khung hợp lệ, không cảnh báo ngoài ý muốn |

Thử thêm khi không có terminal đọc Serial và khi lệnh giả lập đến dồn dập:
bộ phát vẫn đúng nhịp, queue camera vẫn được phục vụ. Chỉ dùng log metadata
sau khi kết nối lại để đối chiếu; không dựa vào việc in log thành công để
quyết định bật/tắt còi.

## 4. Chạy tự động (cách đã dùng ngày 2026-12-14)

1. Mở `tools/board_run.bat` và để cửa sổ đó chạy.
2. Ghi một dòng vào `build/board-run/go.flag`: `<giây> <đường dẫn log> [kịch bản]`. Ví dụ:
   `48 reports/002-alert/03-us1.log tools/scenarios/us1.txt`. Giây = 0 nghĩa là chỉ build.
3. Runner build, nạp, rồi chạy `tools/serial_scenario.py`. Script này reset board, chờ dòng `ALERT_READY`,
   gửi lệnh theo mốc thời gian và ghi `SCENARIO_SENT` vào log.
4. Chấm log: `python tools/check_alert_log.py <log>`. Với bài có lúc PC ngừng đọc cổng, thêm
   `--allow-drops --min-frame-reports 24`.

Các kịch bản có sẵn: `us1.txt` (hai mức, ACK), `us2_us3.txt` (lỗi giả lập, không thấy mặt, lệnh sai),
`us2_real_fault.txt` (dùng với `CONFIG_BRINGUP_FAULT_SCENARIO_NO_FRAMES`), `final_125s.txt` (125 s, PC ngừng
đọc 15 s, lệnh dồn dập).

Không dùng `git add .` khi lưu bằng chứng. Chỉ đưa mã, tài liệu và log metadata đã đọc vào commit. Ảnh/video mặt để thử AI đặt dưới `testdata/` đã được ignore; không commit hoặc push chúng.
