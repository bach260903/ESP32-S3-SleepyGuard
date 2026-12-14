# 01 – T001/T002: thử chân LED và loa (có người quan sát)

Ngày: 2026-12-14. Board: ESP32-S3 N16R8 + OV3660, cổng COM4 (USB Serial/JTAG), cấp nguồn USB 3,3 V.

## Cách thử (T001)
- Firmware probe `main/pin_probe.c` (`CONFIG_BRINGUP_PIN_PROBE=y`, không khởi động camera). Chạy 3 vòng,
  mỗi vòng: GPIO3 mức 1 trong 2 s, rồi mức 0 trong 2 s; sau đó GPIO2 phát 3 tiếng 2 kHz (LEDC timer 1,
  kênh 1, duty 50%), mỗi tiếng 300 ms, cách 700 ms; nghỉ 3 s giữa các vòng. Hai chân thử riêng, không
  đồng thời. Không thử chân camera, flash, PSRAM hay USB.
- Log: `01-pin-probe.log`. Có đủ 29 dòng `PIN_PROBE`, từ `start` đến `done elapsed_ms=29994`. Các bước
  cách nhau đúng 2000 ms (LED), 300 ms và 700 ms (loa).

## Quan sát của người dùng (2026-12-14 16:58)
- **LED GPIO3:** sáng đúng 2 s rồi tắt 2 s, đủ 3 vòng. Mức 1 là sáng, cực tính dương.
- **Loa GPIO2:** kêu đủ 3 tiếng mỗi vòng, đủ 3 vòng.
- **Mạch:** loa 2 dây nối tiếp điện trở 200 Ω, không qua transistor. Dòng đỉnh tối đa khoảng
  3,3 V / 200 Ω ≈ 16,5 mA, dưới giới hạn chân GPIO. LED nối tiếp 200 Ω (theo phép thử 24/25 ngày
  2026-11-24).

## Kết luận (T002)
| Chức năng | Chân | Cực tính | Driver |
| --- | --- | --- | --- |
| LED trạng thái | GPIO3 | mức 1 = sáng | GPIO output |
| Loa cảnh báo | GPIO2 | — | Loa thụ động 2 dây, điện trở nối tiếp 200 Ω; âm 2 kHz qua LEDC timer 1, kênh 1 |

- Đã ghi vào `main/board_pins.h` (`ALERT_LED_GPIO 3`, `ALERT_LED_ON_LEVEL 1`, `ALERT_SPEAKER_GPIO 2`).
- **Về cổng D-013:** không có transistor, chỉ có điện trở hạn dòng. D-013 (cập nhật 2026-12-14, người dùng
  đồng ý) cho phép cách nối này ở bản thử trên bàn: tiếng nhỏ, dòng được giới hạn. Còi lớn cho bản dùng
  trong xe vẫn cần mạch đệm (transistor hoặc MOSFET, hoặc module còi có đệm).
- **GPIO3 là chân strapping** (chọn nguồn JTAG; chỉ có tác dụng khi eFuse tương ứng được bật). Board đã
  khởi động bình thường nhiều lần khi LED vẫn gắn: các lần cấp nguồn (`rst:0x1 POWERON`) và reset khi nạp
  trong spike 003, trong `reports/001-camera/26-*`, và lần khởi động camera ở
  `reports/001-camera/30-d017-copy20-125s.log` (camera chạy, 0 lỗi). Lần khởi động của bản tích hợp
  002 được ghi ở `03-us1-check.md`.
