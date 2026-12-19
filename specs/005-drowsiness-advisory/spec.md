# Feature 005: Đánh giá buồn ngủ theo thống kê và khuyên nghỉ (D-021)

**Nhánh:** `feature/005-drowsiness-advisory` (tách từ `feature/004-face-eye-integration`) · **Ngày:** 2026-12-19
**Nguồn:** góp ý của một người đi trước và bản tổng hợp nghiên cứu `research.md`.

## Bối cảnh

Firmware 004 chỉ báo động khi mắt nhắm liền từ 1,5 giây (ngủ vi mô). Góp ý của người đi trước:
- sản phẩm trên thị trường phần lớn báo nhầm hoặc báo không cần thiết;
- khi thật sự cần thì người lái lại không tỉnh dậy;
- nên dựa vào quy luật sinh học và hành vi lái xe, rút ra quy tắc thống kê, và nói với người lái kiểu
  "bạn có dấu hiệu thiếu ngủ, không đủ tỉnh táo để lái, hãy tấp vào nghỉ".

Nghiên cứu (`research.md`) cho thấy: PERCLOS (tỷ lệ thời gian mắt nhắm) trên vài phút là chỉ số tốt nhất đã được
kiểm chứng; chớp mắt dài và số lần ngủ vi mô tăng trước khi gục; gục đầu là dấu hiệu muộn; nên nghỉ 15 phút mỗi
2 giờ; cảnh báo theo bậc tốt hơn một kiểu; tiếng cảnh báo chỉ làm tỉnh 3–5 phút nên thông điệp phải là "dừng nghỉ";
báo nhầm làm người dùng mất tin tưởng (tỷ lệ phản ứng từ 82 % xuống 35 %).

## Câu chuyện người dùng

- **US1 – Khuyên nghỉ sớm (P1):** người lái có dấu hiệu buồn ngủ (PERCLOS tăng so với đầu chuyến, chớp mắt dài
  lặp lại, hoặc đã có một lần ngủ vi mô) nghe một tín hiệu nhẹ "nên nghỉ" trước khi gục.
- **US2 – Không đủ tỉnh táo (P1):** hai lần ngủ vi mô trong 15 phút, hoặc PERCLOS cao hẳn, cho tín hiệu mạnh
  "tấp vào nghỉ", nhắc lại đến khi người lái thật sự nghỉ.
- **US3 – Còi khó bỏ qua hơn (P2):** báo động ngủ vi mô dày dần lên nếu mắt vẫn nhắm sau 3 giây.
- **US4 – Nhắc nghỉ sau 2 giờ (P3).**

## Yêu cầu

- **FR-001:** Sau khi hiệu chỉnh xong, mỗi khung có mặt được đưa vào bộ theo dõi buồn ngủ. Khung **dùng được**
  khi thấy mặt, đọc được mắt, khung không vỡ và thân ở tư thế lái (khung RỜI TƯ THẾ của D-020 không tính).
- **FR-002:** PERCLOS tính trên 180 giây theo giây, chỉ khi ít nhất nửa số giây có khung dùng được và chuyến đã
  đủ 180 giây. PERCLOS của 180 giây đầu là **mức riêng của người lái**; trên 25 % thì bỏ quy tắc PERCLOS cho
  chuyến đó (camera không đánh giá được, ví dụ kính phản sáng).
- **FR-003:** Bậc 1 khi PERCLOS ≥ max(12 %, mức riêng + 6 điểm), hoặc ≥ 3 lần nhắm 0,5–1,5 giây trong 5 phút,
  hoặc 1 lần ngủ vi mô (lần nhắm ≥ 1,5 giây) trong 15 phút, hoặc lái 2 giờ không nghỉ.
- **FR-004:** Bậc 2 khi PERCLOS ≥ max(20 %, mức riêng + 12 điểm) hoặc ≥ 2 lần ngủ vi mô trong 15 phút. Đã lên
  bậc 2 thì giữ ít nhất bậc 1 cho tới khi nghỉ.
- **FR-005:** Nghỉ = không thấy mặt 15 phút liền; khi đó mọi thống kê bắt đầu lại.
- **FR-006:** Lần nhắm bị huỷ vì thân rời tư thế, và lần nhắm sinh ra do cúi nhìn quá lâu (D-020), không tính
  là chớp mắt dài hay ngủ vi mô.
- **FR-007:** Lên bậc 1: tiếng REST1 (5 bíp nhanh), nhắc lại mỗi 5 phút, lần mới không sớm hơn 60 giây sau lần
  trước. Lên bậc 2: tiếng REST2 (4 bíp dài) ngay, nhắc lại mỗi 2 phút. Không phát khi mặt đã vắng hơn 5 giây.
  Tiếng khuyên nghỉ không bao giờ đè lên báo động hay lỗi camera (chỉ phát khi TỈNH hoặc KHÔNG THẤY MẶT).
- **FR-008:** Báo động ngủ vi mô: 3 giây đầu 200/200 ms như cũ, sau đó 400 ms kêu / 100 ms nghỉ. Giới hạn 1 phút
  và nút xác nhận giữ nguyên.
- **FR-009:** Log chỉ có số: `DROWSY_ADVICE` khi đổi bậc hoặc phát tiếng, `DROWSY_STATE` mỗi chu kỳ báo cáo; bản
  thử có nhãn ghi `EVAL_DROWSY`.

## Tiêu chí thành công

- **SC-001:** Test PC cho từng quy tắc, mốc cửa sổ, mức riêng, chốt bậc 2, nghỉ, thời gian lái, lịch phát tiếng
  và việc bỏ các lần nhắm do tư thế; chạy cả ASan/UBSan.
- **SC-002:** Build bản thường và bản thử 0 cảnh báo; board khởi động và chạy không lỗi, vòng cảnh báo không trễ quá
  60 ms.
- **SC-003:** Chạy lại các log đã có bằng mã C (`tools/replay_eval_log.c`): các lần nhắm giả có chủ ý cho bậc 1
  rồi bậc 2 như thiết kế.
- **SC-004 (mở):** Chạy thật 20–30 phút tỉnh táo ban ngày: 0 tiếng khuyên nghỉ trước mốc 2 giờ. Chưa làm.

## Ngoài phạm vi

Tốc độ xe (không có), giờ trong ngày (chưa có RTC), giọng nói, còi to hơn (D-013), hạ ngưỡng báo động xuống 1 giây
khi đã buồn ngủ (đề xuất trong `research.md`, để lần sau).
