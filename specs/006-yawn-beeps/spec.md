# Feature 006: Phát hiện ngáp, quy luật tiếng bíp, dữ liệu từ camera này (D-022 – D-024)

**Nhánh:** `feature/006-yawn-beeps` (tách từ `feature/005-drowsiness-advisory`) · **Ngày:** 2026-12-21
**Yêu cầu của người dùng:** "nếu có dấu hiệu buồn ngủ thì cảnh báo tài xế lời khuyên là dừng lại nghỉ ngơi; làm thêm
phần ngáp" (09:13), chọn huấn luyện mô hình cho vùng miệng. Lúc 17:35: "tiếng thì píp là đủ rồi nhưng hãy làm cho
nó có quy luật hơn nữa là rời khỏi ghế lái tôi nghĩ không cần phải kêu liên hồi". Giọng nói đã bỏ.

## Câu chuyện người dùng

- **US1 – Tiếng bíp có quy luật (P1):** người lái nhận ra ý nghĩa qua số tiếng bíp: hiệu chỉnh 1-2-3 bíp theo bước,
  lời khuyên nghỉ là nhóm bíp ngắn lặp lại (2 nhóm cho bậc 1, 3 nhóm cho bậc 2), chỉ khi mắt nhắm mới kêu liên tục.
- **US2 – Rời ghế không bị kêu liên hồi (P1):** nhắm mắt rồi đứng dậy rời ghế thì thiết bị chỉ báo 2 lần ngắn, sau
  đó chỉ nháy LED.
- **US3 – Phát hiện ngáp (P2):** board nhận ra cái ngáp (miệng há to 1,5–8 giây); 3 cái ngáp trong 15 phút là một
  dấu hiệu bậc 1.
- **US4 – Học từ chính camera này (P2, D-024):** người dùng chạy vài lượt chụp có nhãn (có kính, không kính, ngày,
  tối, trong xe); mô hình mắt và ngáp được huấn luyện thêm bằng các ô đó cùng dữ liệu có sẵn.

## Yêu cầu

- **FR-001:** Bảng âm thanh theo D-023. Mọi lý do bậc 1 (buồn ngủ, ngáp, lái 2 giờ) cùng một tiếng; log
  `DROWSY_ADVICE` ghi lý do.
- **FR-002:** Pha mất mặt sau khi nhắm (D-018): 2 bíp dài 400 ms lúc bắt đầu pha và lần nữa sau 15 giây, còn lại chỉ LED
  nháy chậm; pha vẫn kết thúc khi thấy lại mặt hoặc sau 1 phút.
- **FR-003:** Tiếng nhắc không bao giờ đè lên báo động hay lỗi camera (như D-019/D-021).
- **FR-004:** Mô hình ngáp: CNN int8 32×32 trên vùng miệng cắt từ 5 điểm mốc (tâm dưới khoé miệng 0,25 lần khoảng
  cách hai mắt, cạnh 1,3 lần, xoay theo đường mắt), huấn luyện trên PC (`spikes/006-yawn/training`), có kiểm tra
  tự động trên board bằng 4 mẫu. Không có tệp mô hình thì firmware vẫn build và chạy, chỉ tắt phần ngáp.
- **FR-005:** Một cái ngáp: xác suất ≥ 0,6 rồi giữ ≥ 0,4 trong 1,5–8 giây; chỗ hụt hoặc mất khung dưới 0,4 giây
  không cắt đôi cái ngáp. 3 cái trong 15 phút là lý do bậc 1 (`DROWSY_R_YAWN`). Từ D-032 thêm hai điều: trung bình trong
  lúc đó ≥ 0,80, và miệng há không quá 25 % thời gian trước đó (khoảng 30 giây).
- **FR-006:** Log chỉ có số: `YAWN_READY`, `YAWN_EVENT`, `ALERT_CUE`; bản thử có nhãn thêm `py=` mỗi khung và
  `EVAL_YAWN`. Không lưu, không gửi ảnh (D-009), trừ bản chụp dữ liệu ở FR-007.
- **FR-007 (D-024):** bản thử kiểu CAPTURE gửi ô xám 48×48 của hai mắt và miệng (`EVAL_CROP`, base64) tối đa 4 lần
  mỗi giây, có nhãn; `tools/crops_from_log.py` đổi sang `.npz`; `train_eye_board.bat` và `train_yawn.bat` trộn
  chúng với dữ liệu có sẵn. Log và `.npz` chỉ ở `build/`, xoá sau khi huấn luyện.

## Tiêu chí thành công

- **SC-001:** Test PC (đỏ rồi xanh): hình dạng các tiếng nhắc, pha mất mặt mới, phát hiện ngáp, đếm ngáp trong D-021.
- **SC-002:** Board: kịch bản hiệu chỉnh và lời khuyên nghe đúng bảng D-023; nhắm mắt rồi che camera: chỉ 2 nhóm bíp
  rồi im, LED vẫn nháy.
- **SC-003:** Mô hình ngáp trên người thử của YawDD: nhận ≥ 85 % khung ngáp, ≥ 90 % khung nói chuyện không bị coi là
  ngáp; bài thử có nhãn trên board: 3/3 cái ngáp được đếm, 0 cái ngáp khi nói hay cười.
- **SC-004:** Mô hình mắt huấn luyện thêm: trên lượt chụp giữ lại để kiểm tra, mắt mở bị đọc là nhắm và mắt nhắm bị
  đọc là mở đều ít hơn mô hình v2 hiện tại, và trên tập công khai không kém hơn quá 1 điểm phần trăm.

## Ngoài phạm vi / rủi ro

- Một mô hình chung cho mắt và miệng, và mô hình to hơn: không làm (D-022).
- Ngáp che miệng bằng tay sẽ không được đếm. Lúc ngáp mắt hay nheo lại, có thể bị đọc là nhắm: cần đo.
- Dữ liệu YawDD chỉ dùng để huấn luyện, không đưa ảnh vào Git hay vào firmware.
