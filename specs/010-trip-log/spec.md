# Feature 010: Ghi lại chuyến đi bằng số (D-031)

**Nhánh:** `feature/010-trip-log` · **Ngày:** 2026-12-23
**Yêu cầu của người dùng:** "xem có gì hay ho thì thêm vào". Lý do chọn: bước tiếp theo là thử trên xe thật, nơi không có máy
tính để đọc log.

## Câu chuyện người dùng

- **US1 – Thử trên xe chỉ với sạc USB (P1):** lái xong về nhà cắm board vào máy tính, mở trang, thấy lại cả chuyến: lúc nào báo
  động, lúc nào ngáp, lúc nào không thấy mặt, mắt nhắm bao nhiêu phần thời gian.
- **US2 – Biết báo nhầm bao nhiêu lần mỗi giờ (P1):** xem từng lần báo động trong một phút quanh nó, và lưu số liệu ra tệp CSV để
  chỉnh ngưỡng.

## Yêu cầu

- **FR-001:** Mỗi giây một bản ghi 16 byte (trạng thái, tỉ lệ nhắm mắt, tư thế) và mỗi sự kiện một bản ghi. Chỉ là số, không bao giờ
  có hình.
- **FR-002:** Ghi vào flash của board, giữ khoảng 72 giờ gần nhất; đầy thì chuyến cũ nhất nhường chỗ.
- **FR-003:** Rút điện lúc nào cũng được: mất nhiều nhất bản ghi đang viết dở, không hỏng phần còn lại.
- **FR-004:** Ghi chuyến đi không bao giờ làm chậm việc canh: việc ghi ở tác vụ ưu tiên thấp nhất, hàng đợi đầy thì bỏ bản ghi;
  flash hỏng thì thôi ghi. Xoá flash (làm hai lõi đứng khoảng 50 ms) làm lúc khởi động, trước khi camera chạy.
- **FR-005:** Trang `tools/xem_truc_tiep.html` liệt kê các chuyến, vẽ lại một chuyến, lưu CSV, và xoá hết khi người dùng bấm hai lần.
- **FR-006:** Không gửi đi đâu: chỉ đọc được qua cáp USB.
- **FR-007:** Tắt được khi dựng firmware (`BRINGUP_TRIP_LOG`).

## Tiêu chí thành công

- **SC-001:** Bài kiểm tra PC: 4.000 lần mất điện ở thời điểm ngẫu nhiên, mọi bản ghi đã viết xong đều đọc lại được, không có bản ghi
  nào không thật.
- **SC-002:** Board: khởi động lại nhiều lần, các chuyến trước còn nguyên; vòng lặp còi không trễ quá 60 ms khi đang ghi; tốc độ
  khung không đổi.
- **SC-003:** Trang đọc đủ một chuyến dài từ board, không thiếu dòng.
- **SC-004 (cần người):** một chuyến thử trên xe đang chạy (có người khác lái, người thử ngồi ghế bên), xem lại trên trang.

## Ngoài phạm vi

- Giờ thật của chuyến đi (board không có đồng hồ), thẻ nhớ, Wi-Fi.
