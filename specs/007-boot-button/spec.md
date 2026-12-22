# Feature 007: Nút BOOT – tắt tiếng và hiệu chỉnh lại (D-026)

**Nhánh:** `feature/007-boot-button` (tách từ `feature/006-yawn-beeps`) · **Ngày:** 2026-12-22
**Yêu cầu của người dùng:** "xong lượt mắt kính nữa là thôi xem có gì hay ho thì thêm vào". Chọn nút BOOT vì nó giải
quyết đúng khó khăn vừa gặp: đeo hay tháo kính, đổi ánh sáng thì phải hiệu chỉnh lại, mà trước đây phải khởi động lại
cả thiết bị. Không cần mua thêm gì, và thực hiện phần "nút vật lý" còn để ngỏ ở D-006.

## Câu chuyện người dùng

- **US1 – Tắt tiếng (P1):** còi đang kêu, người lái nhấn nút là còi im ngay; lần nhắm mắt sau vẫn kêu bình thường.
- **US2 – Hiệu chỉnh lại (P1):** đỗ xe, đeo kính vào, giữ nút 2 giây, nghe 1-2-3 bíp như lúc khởi động. Không phải rút
  điện, và thiết bị vẫn nhớ đã lái bao lâu, đã ngáp hay ngủ gật mấy lần.

## Yêu cầu

- **FR-001:** Nhấn (lọc rung 30 ms) → ACK như D-006: còi báo động, còi mất mặt hoặc còi lỗi camera im đến hết đợt đó.
  Có tác dụng ngay khi nhấn xuống, không chờ thả tay.
- **FR-002:** Giữ 2 giây → hiệu chỉnh mắt lại từ đầu, một lần cho mỗi lần giữ. Còi đã im từ lúc nhấn; báo động được kết
  thúc ở tiếng bíp đầu tiên, nên các tiếng bíp hướng dẫn luôn nghe được. Báo động mắt chỉ nghỉ trong lúc đo (khoảng
  9 giây mỗi lần thử); trước đó và giữa hai lần thử, ngưỡng cũ vẫn canh. Không bắt đầu được trong 20 giây thì bỏ và giữ
  ngưỡng cũ, phát 1 bíp dài (D-028).
- **FR-003:** Hiệu chỉnh lại **không xoá** lịch sử chuyến đi (D-021): thời gian lái, số lần ngủ gật, chớp dài, ngáp và
  bậc 2 đã có vẫn giữ. Chỉ PERCLOS đếm lại vì ngưỡng nhắm đã đổi; mức riêng của người lái chỉ lấy lại nếu còn trong
  15 phút đầu.
- **FR-004:** Nút đang bị nhấn sẵn lúc khởi động (hoặc chân bị chập) thì không sinh sự kiện nào cho đến khi thấy nhả một lần.
- **FR-005:** Nút chạy ở tác vụ riêng, ưu tiên thấp; hỏng hay thiếu nút không ảnh hưởng camera, nhận diện và còi
  (constitution I). Log: `BUTTON_READY`, `BUTTON_EVENT ev=PRESS|HOLD`, `CALIB_START reason=request`.

## Tiêu chí thành công

- **SC-001:** Test PC (đỏ rồi xanh) cho nút, cho lịch sử chuyến đi, và cho cả chuỗi khung hình → còi với mã thật của
  `detect_service.c`.
- **SC-002:** Board: khởi động bình thường, `BUTTON_READY result=ok`, tốc độ khung không giảm.
- **SC-003 (cần người):** nhấn nút lúc còi kêu → im trong 100 ms; giữ 2 giây → hiệu chỉnh lại, nghe đủ 1-2-3 bíp.

## Giới hạn

- GPIO0 là chân chọn chế độ khởi động: đang giữ nút mà cấp điện hoặc bấm RESET thì board vào chế độ nạp, không chạy.
- Hiệu chỉnh lại khi xe đã đỗ: khoảng 9 giây đang đo không có báo động mắt.
- Mở cổng USB-UART bằng phần mềm điều khiển DTR/RTS có thể kéo GPIO0 xuống như nhấn nút; cổng USB gốc (COM4) thì không.
