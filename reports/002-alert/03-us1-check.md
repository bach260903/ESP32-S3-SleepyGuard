# 03 – T005–T008: US1 cảnh báo hai mức (board)

Ngày: 2026-12-14. Bản build thường (`CONFIG_BRINGUP_ALERT_MOCK_INPUT=y`, không fault injection), camera
copy mode 20 MHz.

## Test PC
- Đỏ trước: `03-us1-red.txt` (API rỗng, các nhóm us1_* rớt). Xanh: `03-us1-green.txt`, rồi toàn bộ ở
  `05-us3-green.txt`.

## Board
- Kịch bản `tools/scenarios/us1.txt`, gửi bằng `tools/serial_scenario.py`. Log: `03-us1.log`. Build, nạp và
  sdkconfig: `03-us1-build.txt`, `03-us1-flash.txt`, `03-us1-sdkconfig.txt`.
- Lần thử đầu (`03-us1-attempt1-no-input.log`) không nhận lệnh: đọc console không qua driver không thấy dữ
  liệu, nên chương trình gửi lệnh trên PC bị treo. Đã sửa: cài driver USB Serial/JTAG
  (`usb_serial_jtag_vfs_use_driver`, đọc bằng `usb_serial_jtag_read_bytes`) và thêm `write_timeout` phía PC.
  Ghi log ở chế độ driver chỉ chờ tối đa 50 ms một lần, sau đó bỏ dòng nếu PC không đọc; xem kiểm tra ở
  `06-final-check.md`.
- Chấm tự động (`tools/check_alert_log.py`, `03-us1-autocheck.txt`):
  - NGHI NGỜ sau 753, 755, 756, 759 ms (yêu cầu 750–850); BÁO ĐỘNG sau 1513, 1515, 1519 ms (1500–1600).
  - Còi tắt sau OPEN/ACK: 0 ms (yêu cầu ≤ 100); sau ACK không kêu lại trong cùng đợt; đợt nhắm mới
    (giây 34) kêu lại.
  - Nhắm rồi mở trước 750 ms (giây 28): không chuyển trạng thái. Hai lệnh CLOSED liên tiếp (giây 23 và
    23,5) giữ mốc bắt đầu đầu tiên. Lệnh sai `eye closed` bị từ chối (`unknown_command`), không đổi trạng
    thái.
  - Camera vẫn chạy trong lúc kêu: 9 FRAME_REPORT, invalid=0, 21,6–22,2 FPS.
- Quan sát: người dùng xác nhận 2026-12-14 20:22: LED và loa đúng như bảng kịch bản (lần chạy 17:35; chạy lại 20:22 `08-rerun-us1.log`, chấm tự động PASS).
- Nút bấm vật lý: chưa dùng. Chưa có chân nút nào được kiểm chứng ở T001, nên ACK chỉ qua lệnh `ALERT ACK`.
