# Tasks: Feature 010 – ghi lại chuyến đi (D-031)

- [x] T001 `components/trip_log`: vòng ghi trên flash, bản ghi 16 byte có byte kiểm tra viết sau cùng; test PC với flash giả và
  4.000 lần mất điện.
- [x] T002 `main/trip_service.c`: tác vụ ghi, lệnh `TRIP LIST`, `TRIP DUMP <số>`, `TRIP ERASE ALL`; phân vùng `trips` 4 MB.
- [x] T003 Nối vào `detect_service`, `alert_service`, `button_service`; test PC: số liệu tới nơi (`test_trip_record`).
- [x] T004 Trang: danh sách chuyến, vẽ lại, phóng to quanh sự kiện, lưu CSV, xoá.
- [x] T005 Board: ghi, khởi động lại, đọc lại, xoá; chạy 20 phút (SC-002, SC-003): `reports/010-trip-log/01-trip-recorder-check.md`.
- [ ] T006 Người dùng: một chuyến thử thật (SC-004).
