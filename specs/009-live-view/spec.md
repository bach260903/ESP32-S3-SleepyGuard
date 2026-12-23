# Feature 009: Xem trực tiếp trên máy tính (D-029)

**Nhánh:** `feature/008-glasses-eyes` · **Ngày:** 2026-12-23
**Yêu cầu của người dùng:** "xem có gì hay ho thì thêm vào".

## Câu chuyện người dùng

- **US1 – Thấy máy đang đọc gì (P1):** cắm USB, mở trang, bấm Kết nối board: thấy ngay mắt mở hay nhắm, máy đang ở trạng
  thái nào.
- **US2 – Đặt camera và đeo kính cho đúng (P1):** trang nói thẳng "Rõ", "Tạm được" hay "Khó đọc", và nên ngồi gần hơn, dịch
  sang đâu.
- **US3 – Trình bày sản phẩm (P2):** người xem hiểu máy hoạt động mà không cần thấy hình khuôn mặt. Không có board vẫn xem
  thử được với số liệu giả.

## Yêu cầu

- **FR-001:** Board chỉ gửi số, chỉ khi được hỏi (`LIVE ON`), tự dừng sau 60 giây nếu không hỏi lại; `LIVE OFF` dừng ngay.
- **FR-002:** Xem trực tiếp không đổi bất kỳ quyết định nào và không làm chậm việc canh.
- **FR-003:** Trang là một tệp HTML, mở được khi không có mạng, không gọi ra ngoài.
- **FR-004:** Trang chỉ gửi bốn lệnh: `LIVE ON`, `LIVE OFF`, `CALIBRATE`, `ALERT ACK`.
- **FR-005:** Chữ trên trang là tiếng Việt thường ngày; số nào hiện ra cũng có một câu nói nó nghĩa là gì.
- **FR-006:** Xem thử với số liệu giả phải ghi rõ là giả.

## Tiêu chí thành công

- **SC-001:** Bài kiểm tra PC: có người xem trực tiếp thì báo động vẫn đúng như không có.
- **SC-002:** Board: có dòng LIVE trong lúc được hỏi, không còn dòng nào 60 giây sau lần hỏi cuối; tốc độ khung không đổi.
- **SC-003:** Trang đọc được dòng thật của board; rút cáp thì báo và kết nối lại được.
- **SC-004 (cần người):** mở trang trên máy của người dùng, kết nối board thật, làm đủ: hiệu chỉnh, nhắm mắt, ngáp, rời ghế.

## Ngoài phạm vi

- Trang cho điện thoại, Wi-Fi: cần quyết định mới (D-029).
- Lưu lại chuyến đi.
